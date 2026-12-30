#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
// A facility, planned from a seed
struct FacilityLayout
{
    // How big a cell is, and how tall a floor
    static constexpr float kCell = 3.0f;
    static constexpr float kStorey = 3.6f;     // floor to floor
    static constexpr float kClearHeight = 3.0f; // floor to ceiling
    static constexpr float kSlab = 0.6f;       // floor and roof thickness
    static constexpr float kDuctHeight = 1.2f; // crawlspace headroom
    static constexpr float kDuctWidth = 1.2f;  // and across, the same

    enum class Cell : uint8_t
    {
        Solid,    // nothing: behind walls
        Room,
        Corridor,
        Stair,
        Duct,     // crawlspace
        Outside,  // not part of the building at all
        Void
    };

    enum class RoomKind : uint8_t
    {
        Office,
        Store,   // small, shelves
        Lab,     // medium, benches
        Hall,    // large, pillars
        Plant    // machinery, low light
    };

    enum class Purpose : uint8_t
    {
        None,
        Lobby,     // where everybody comes in
        Office,
        Control,   // consoles along the walls and a big screen
        Lab,
        Quarters,  // where people sleep
        Mess,      // where people eat
        Kitchen,
        Washroom,  // basins, toilets in their stalls, showers
        Medbay,    // beds, a cabinet, a basin
        Store,     // shelving with boxes on it, a pallet
        Workshop,
        Plant,     // the machinery that keeps it going
        Servers,   // racks of computers in rows, a console
        Warehouse, // racking in rows, pallets
        // On the sea's floor (Program::Subsea)
        DiveLocker,    // where everybody comes in, by the moon pool
        Decompression,
        PumpRoom,      // what keeps the sea out
        WetLab,
        // At an outpost (Options::house)
        Shop,          // shelves in aisles, a counter
        Assembly       // where ships' parts are worked on
    };
    enum class Program : uint8_t
    {
        Generic,
        Research,
        Industrial,
        Depot,
        Living,
        Comms,
        Observatory,
        Field,
        Subsea // on the sea's floor
    };
    static const char* PurposeName(Purpose purpose);

    // A room's furnishing, one piece to a cell
    enum class Fitting : uint8_t
    {
        Reception,
        Seat,      // a bench seat against a wall
        PlantPot,
        Noticeboard,
        Desk,      // with its chair and a screen on it
        Cabinet,   // filing
        Console,
        Wallscreen,
        LabBench,  // with what is being worked on, on it
        FumeHood,
        Bed,
        Bunk,
        Table,     // with a bench either side
        Counter,
        Cooker,
        Fridge,
        Basin,     // with a mirror over it
        Toilet,    // in its stall
        Shower,
        MedBed,
        Shelving,  // with boxes on it
        Pallet,    // stacked with crates
        Workbench, // with a vice and a board of tools over it
        Drum,
        Generator,
        Pump,
        Rack,      // a server rack
        Racking,   // a bay of warehouse racking, loaded
        Terminal,  // a plain bench, nothing on it
        Mirror,    // on a wall, over nothing
        // On the sea's floor (Program::Subsea)
        SuitRack,
        Chamber,   // a decompression chamber
        Tank       // a specimen tank
    };
    struct Fitted
    {
        Fitting kind = Fitting::Desk;
        int floor = 0;
        glm::vec2 at{0.0f};
        float yaw = 0.0f;
        bool wall = true;
    };
    // How much room one takes
    static glm::vec3 FittingSize(Fitting kind);
    static glm::vec3 MirrorFace(Purpose purpose);

    struct Room
    {
        int floor = 0;
        glm::ivec2 min{0};  // cells, inclusive
        glm::ivec2 max{0};  // cells, inclusive
        RoomKind kind = RoomKind::Office;
        bool dark = false;  // its lights are out
        Purpose purpose = Purpose::None;
        bool tall = false;
        bool clean = false; // a lab kept clean
    };

    // A doorway on the edge between two cells
    struct Door
    {
        int floor = 0;
        glm::ivec2 cell{0};
        int side = 0;
        bool hasDoor = true; // otherwise an open archway
        bool locked = false;
        int room = -1;
    };

    // A window inside, in the wall between a room and the corridor past it
    struct Window
    {
        static constexpr float kLow = 1.05f;  // over the floor
        static constexpr float kHigh = 2.15f;
        static constexpr float kWide = 2.2f;
        int floor = 0;
        glm::ivec2 cell{0};
        int side = 0;
        int room = -1;
        int blind = 0; // hung in it on the room's side
        bool front = false; // a shop's, nearly from floor to ceiling
        float Low() const { return front ? 0.3f : kLow; }
        float High() const { return front ? 2.38f : kHigh; }
        float Wide() const { return front ? 2.66f : kWide; }
    };

    struct Stairwell
    {
        int floor = 0;
        glm::ivec2 min{0};      // a flight's one cell wide, three long
        glm::ivec2 max{0};
        bool alongX = false;    // which way the flight runs
        bool rising = true;     // up towards +axis, or towards -axis
        enum class Way : uint8_t
        {
            Flight,
            Ladder,
            Lift
        };
        Way way = Way::Flight;
        int levels = 1; // how many floors up from `floor` it goes
        int Top() const { return floor + levels; }
    };

    // A run of crawlspace, as the cells it goes through
    struct Mouth
    {
        glm::ivec2 duct{0};
        glm::ivec2 open{0};
    };
    struct Duct
    {
        int floor = 0;
        std::vector<glm::ivec2> cells;
        std::vector<Mouth> mouths;
        int fromRoom = -1;
        int toRoom = -1;
    };

    enum class LampMood : uint8_t
    {
        Steady,
        Flicker,
        Failing,
        Dead,
        Emergency
    };

    struct Lamp
    {
        int floor = 0;
        glm::vec2 at{0.0f}; // cells, fractional
        LampMood mood = LampMood::Steady;
        int circuit = 0;
    };

    enum class Thing : uint8_t
    {
        Locker,
        Supplies,   // a place a few items are left
        AmmoCrate,
        Keycard,
        Pillar,
        Breaker
    };

    struct Placed
    {
        Thing thing = Thing::Supplies;
        int floor = 0;
        glm::vec2 at{0.0f}; // cells, fractional
        float yaw = 0.0f;
        glm::vec2 size{1.0f}; // metres across and deep
        float height = 1.0f;
    };

    // A doorway out of the building, in its outer wall on the ground floor
    struct Exit
    {
        glm::ivec2 cell{0};
        int side = 0;
        int room = -1; // the room it opens into, or -1 for a corridor
        // A vehicle bay's (Planner::AddBay)
        bool bay = false;
        // Joined by a covered way to another building's (SitePlan::Tube)
        bool tubed = false;
        bool covered = false; // by one open at the sides
        bool roomy = false;
        // Its door gone, and the wall round it torn open
        bool torn = false;
    };

    enum class Massing : uint8_t
    {
        Block,
        L,
        T,
        U,
        H,
        Cross,
        Court,
        Stepped,
        Tower,
        Buried // mostly under the ground
    };

    // An outpost's building, laid out for what it is
    enum class House : uint8_t
    {
        None,
        Store,
        Yard,
        Workshop,
        Works,      // a workshop nobody trades at
        Quarters,
        Offices,
        Operations,
        Mall        // everything an outpost has, along a concourse
    };

    // The cells of a place whose shape is settled already: a station's, a ship's
    struct Frame
    {
        int floors = 1;
        std::vector<int> heights;    // storeys over each cell
        std::vector<uint8_t> halls;  // the ways through, on every floor there is
        struct Whole
        {
            int floor = 0;
            glm::ivec2 min{0};
            glm::ivec2 max{0};
            Purpose purpose = Purpose::None; // or as it falls out
        };
        std::vector<Whole> rooms;    // each one room
        glm::ivec2 exit{0};
        int exitSide = 3;
    };

    // How big a building to plan, and how it meets the outside
    struct Options
    {
        std::shared_ptr<const Frame> frame;
        // One of an outpost's, its front on `exitSide`, its door at `exitAlong`
        House house = House::None;
        int width = 24;
        int depth = 24;
        int minFloors = 2;
        int maxFloors = 3;
        // Doorways out of it, and which side the first faces (-1 whichever)
        int exits = 0;
        int exitSide = -1;
        // Where along that side the first is, where a way out can be there
        int exitAlong = -1;
        // The fewest cells across it may be either way
        int least = 10;
        // A house's, so that it is not a plain block: 1 without its back right, 2 its front left, 4 its front right (two floors only), 8 its top floor shorter
        int cut = 0;
        // A mall's: which of the three are traded at in it (1 workshop, 2 stores, 4 shipyard), and what else it is for
        int trades = 7;
        House theme = House::Mall;
        // Floors under the ground (basements), below the others
        int basements = 0;
        Massing massing = Massing::Block;
        // A doorway out in its wall facing this way a floor under the ground
        int tunnelSide = -1;
        Program program = Program::Generic;
        // A mine's: a doorway out of its lowest floor through its outside wall
        bool cave = false;
        int caveSide = -1;
        // On the sea's floor
        bool moonPool = false;
        // Half fallen in
        bool ruined = false;
        // Buried, all of it but a small house over the stairs down
        bool sunken = false;
        glm::vec3 origin{64.0f, 0.0f, -30.0f};
    };

    uint32_t seed = 0;
    // Where the corner of cell (0, 0) is, at ground-floor level
    glm::vec3 origin{64.0f, 0.0f, -30.0f};
    int floors = 2;
    // Which of them is at the ground
    int ground = 0;
    // Its workshops', stores' and warehouses' doors heavy ones, as well as its machinery's
    bool heavyDoors = false;
    float GroundLevel() const { return origin.y + static_cast<float>(ground) * kStorey; }
    int width = 24; // cells along x
    int depth = 24; // cells along z
    std::vector<Cell> cells; // floors * depth * width
    std::vector<int> roomOf; // the room each cell belongs to, or -1
    std::vector<Room> rooms;
    std::vector<Door> doors;
    std::vector<Window> windows;
    std::vector<Stairwell> stairwells;
    std::vector<Duct> ducts;
    // Where a duct on an upper floor runs over a room or a corridor of the floor under it
    struct Drop
    {
        int floor = 0;          // the duct's floor
        glm::ivec2 cell{0};
    };
    std::vector<Drop> drops;
    std::vector<Lamp> lamps;
    std::vector<Placed> things;
    std::vector<Fitted> fittings;
    std::vector<Exit> exits;
    // Where its breaker box hangs, of a place with no walls laid out here (a ship): on its wall at the floor, and which way it faces
    struct Board
    {
        bool there = false;
        glm::vec3 at{0.0f};
        float yaw = 0.0f;
        glm::quat lean{1.0f, 0.0f, 0.0f, 0.0f}; // of a wall that does
    };
    Board board;
    // Doorways out a floor under the ground, into a passage to another building (SitePlan)
    std::vector<Exit> tunnels;
    // On its lowest floor, a mine's (Options::cave)
    std::vector<Exit> caves;
    int entranceRoom = -1;   // where everybody comes in
    int lairRoom = -1;       // dark and out of the way
    // Where an outpost's store, yard or workshop is traded at, in cells, and which way that faces
    struct Service
    {
        bool there = false;
        glm::vec2 at{0.0f};
        glm::ivec2 front{0, 1};
        int room = -1;
    };
    Service service;
    // The three in a mall: workshop, stores, shipyard
    std::array<Service, 3> stalls;
    // The cells of its concourse, on every floor, or nothing
    std::vector<uint8_t> concourse;
    bool Concourse(int x, int z) const;
    // Open up through the floor over it
    bool OpenAbove(int floor, int x, int z) const;
    // Under the concourse's glass
    bool Skylit(int x, int z) const;
    // On the sea's floor (Options::moonPool)
    glm::ivec2 moonPool{-1};
    bool HasMoonPool() const { return moonPool.x >= 0; }

    // What has become of it (SitePlan, by its seed)
    enum class Condition : uint8_t
    {
        Kept,
        Abandoned,
        Hurried,
        Burnt
    };
    Condition condition = Condition::Kept;
    bool frozen = false;
    bool overgrown = false;
    // Flooded, where water got in and nobody pumps it out
    int flooded = -1;
    float floodDepth = 0.0f;

    // How it looks from outside
    struct Outside
    {
        enum class Windows : uint8_t
        {
            None,
            Strip,   // a band of glass along each floor
            Punched, // a window to a bay
            Tall     // a tall window to a bay, a bar across it
        };
        glm::vec3 cladding{0.24f, 0.25f, 0.25f};
        std::string surface = "building_cladding";
        glm::vec3 trim{0.16f, 0.17f, 0.18f};
        glm::vec3 accent{0.62f, 0.46f, 0.16f};
        Windows windows = Windows::None;
        int windowEvery = 1;     // a window to every bay, every second
        float windowSize = 1.0f;
        bool bands = false;      // a band round it at every floor
        int ribEvery = 0;        // an upright rib every so many bays
        bool stripe = false;     // a band of the accent colour round its top
        bool canopies = false;   // a canopy over every way out
        // Every way out through an airlock (FacilityMap)
        bool airlocks = false;
        // No air outside to breathe: its windows are made to hold it in
        bool sealed = false;
        // What it is called, on a sign by its main way out (SitePlan::Signpost)
        std::string label;
        bool roofing = false;    // the roof covered
        int units = 0;           // plant boxes on the roof
        int vents = 0;           // vent pipes on the roof
        int stacks = 0;
        bool solar = false;      // rows of panels over the roof
        bool antenna = false;    // a mast on the roof
        int dishes = 0;          // dishes on the roof, turned up to the sky
        bool dome = false;       // a dome on the roof (an observatory's)
        // Built for the sea's floor
        bool subsea = false;
        // Inside a hull, a station's or a ship's, with an outside of its own (StationOutside)
        bool hull = false;
        // And with no weight in it: nothing loose left lying on its floors
        bool adrift = false;
        bool standalone = true;
        // One of an outpost's, people at work in it
        bool outpost = false;
        // How its walls and floors inside are painted, over their own colour
        glm::vec3 walls{1.0f};
        glm::vec3 floors{1.0f};
        // What they are made of in a station: 0 as in any building
        enum class Fit : uint8_t
        {
            Building,
            Plate,   // hull panels, a deck of tread plate
            Shell,   // moulded panels, pale
            Tile,    // small tiles, clean
            Grate,   // dark panels, a deck of grating
            Block    // bare structure
        };
        Fit fit = Fit::Building;
        std::array<float, 4> drifted{};
        // Snow lies round it
        bool snowed = false;
    };
    Outside outside;

    // Set into a hillside
    struct Bank
    {
        int side = -1;
        float height = 0.0f;
        float hold = 0.0f;
        float run = 0.0f;
    };
    Bank bank;
    // Half fallen in (Options::ruined)
    struct Ruin
    {
        glm::ivec2 min{0};
        glm::ivec2 max{-1};
        std::vector<int> heights;
        // Where it broke into what still stands
        struct Breach
        {
            glm::ivec2 cell{0};
            int side = 0;
            int floor = 0;
            float low = 0.0f;  // the hole from so high over that floor
            float high = 2.6f; // to so high
            float from = 0.25f;
            float to = 2.75f;   // to so far
        };
        std::vector<Breach> breaches;
        std::vector<glm::ivec3> fallen;
        // Corridors its ceiling came down in, x, floor and z: no way through
        std::vector<glm::ivec3> blocked;
        bool Blocked(int floor, int x, int z) const { return std::find(blocked.begin(), blocked.end(), glm::ivec3(x, floor, z)) != blocked.end(); }
        // Walls inside near it broken through, where there was no doorway
        struct Broken
        {
            int floor = 0;
            glm::ivec2 cell{0};
            int side = 0;
            float high = 2.4f;
            float low = 0.0f; // What is left standing of it under the hole
            float from = 0.45f;
            float to = 2.55f;
        };
        std::vector<Broken> broken;
        bool Has() const { return !heights.empty(); }
        int Height(int x, int z) const
        {
            if (heights.empty() || x < min.x || z < min.y || x > max.x || z > max.y)
            {
                return 0;
            }
            return heights[static_cast<size_t>((z - min.y) * (max.x - min.x + 1) + (x - min.x))];
        }
    };
    Ruin ruin;
    // How high the bank stands against the outside of its walls at a place on the ground there
    float BankAt(glm::vec2 at) const;

    // How many storeys each cell has, from the lowest (basements and all)
    std::vector<int> heights;
    int Height(int x, int z) const;

    // The building's outside wall, in straight runs along the edges of its cells
    struct OuterWall
    {
        int side = 0;
        int line = 0;
        int from = 0;
        int to = 0;
        int low = 0;
        int high = 0;
    };
    std::vector<OuterWall> OuterWalls() const;
    // Every outside corner of it
    struct OuterCorner
    {
        glm::ivec2 at{0};
        glm::ivec2 out{0};
        int low = 0;
        int high = 0;
    };
    std::vector<OuterCorner> OuterCorners() const;

    static FacilityLayout Generate(uint32_t seed, const Options& options = {});

    Cell At(int floor, int x, int z) const;
    int RoomAt(int floor, int x, int z) const;
    // The stairwell (its index) a cell is part of on a floor
    int WellAt(int floor, int x, int z) const;
    bool Open(int floor, int x, int z) const;
    size_t Index(int floor, int x, int z) const
    {
        return (static_cast<size_t>(floor) * static_cast<size_t>(depth) + static_cast<size_t>(z)) * static_cast<size_t>(width) +
               static_cast<size_t>(x);
    }

    // Everywhere a person can reach from the entrance, walking and climbing stairs
    std::vector<bool> Reachable(bool throughLocked) const;
};

} // namespace pred
