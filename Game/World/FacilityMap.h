#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Player/PlayerTypes.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/HullTear.h"
#include "Game/World/LevelLights.h"
#include "Game/World/WorldObjects.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
class MeshLibrary;

namespace FacilitySpec
{
// The corner of cell (0, 0) on the ground floor
inline constexpr glm::vec3 kOrigin{64.0f, 0.0f, -30.0f};
// The facility every machine builds until the host says otherwise
inline constexpr uint16_t kDefaultSeed = 1;
// The building's outside wall (FacilityMap's shell)
inline constexpr float kHalfWall = 0.1f;
inline constexpr float kShellThickness = 0.38f;
inline constexpr float kCladding = 0.04f;
inline constexpr float kParapet = 0.9f;
inline constexpr float kCapHeight = 0.08f;
inline constexpr float kDoorWidth = 1.2f;
inline constexpr float kDoorHeight = 2.2f;
// A vehicle bay's doorway (FacilityLayout::Exit::bay)
inline constexpr float kBayWidth = 2.6f;
inline constexpr float kBayHeight = 2.7f;
inline float ExitWidth(const FacilityLayout::Exit& exit) { return exit.bay ? kBayWidth : kDoorWidth; }
inline float ExitHeight(const FacilityLayout::Exit& exit) { return exit.bay ? kBayHeight : kDoorHeight; }
// An airlock built out from a way out (FacilityLayout::Outside::airlocks)
inline constexpr float kAirlockDepth = 4.2f;
inline constexpr float kAirlockWidth = 3.8f;
inline constexpr float kAirlockHeight = 3.1f;
// A way out's airlock built inside the building (FacilityLayout::Exit::roomy)
inline constexpr float kInsideAirlockWidth = 5.2f;
inline constexpr float kInsideAirlockDepth = 4.9f;
inline constexpr float kInsideAirlockHeight = 2.85f;
inline constexpr float kCleanAirlockDepth = 2.0f; // a clean room's, built into the room
inline constexpr float kCleanAirlockWidth = 2.4f;
inline constexpr float kCleanAirlockHeight = 2.7f;
inline constexpr float kAirlockWall = 0.2f;
// A lift (FacilityLayout::Stairwell::Way::Lift, run by Lifts)
inline constexpr float kLiftPit = 0.3f;
inline constexpr float kLiftDoorWidth = 1.2f;
inline constexpr float kLiftDoorHeight = 2.25f;
inline constexpr float kLiftCarWidth = 2.4f;
inline constexpr float kLiftCarFloor = 0.12f;
inline constexpr float kLiftCarHeight = 2.5f;
} // namespace FacilitySpec

// A generated facility, built
class FacilityMap
{
public:
    // One solid box of the building, in world space
    struct Piece
    {
        enum class Kind : uint8_t
        {
            Floor,   // the top of a slab
            Ceiling, // the rest of a slab
            Wall,
            Duct,    // a crawlspace's roof
            Pillar,
            Fill,    // solid under the top of a flight of stairs
            Cladding, // the building's outside finish
            Sill,     // the threshold plate across a way out
            // What dresses its outside (Blueprint::dressing)
            Glazing,  // a window's glass
            Trim,     // frames, bands, ribs, corners, canopies
            Accent,   // the accent colour
            Kit,      // plant, vents, masts and dishes on the roof
            Roofing,
            Foundation,
            // A room's furnishing (FacilityFurniture)
            Furniture,
            Wood,
            Cardboard,
            Fabric,
            Bedding,
            Steel,
            DarkSteel,
            Enamel, // sheet steel, painted
            Paint,
            Plastic,
            DarkPlastic,
            Screen,
            Porcelain,
            Mirror,
            Leaf,
            // Signs (FacilityMap's Signage)
            Lettering,
            ExitSign,
            // What has become of a building (FacilityCondition)
            Paper,
            Frost,
            Rubble,
            Own,
            RockFloor,
            Earth,
            // A prop's pages and labels (Surfaces::Prints), its lit screens, and what is seen through
            Print,
            Display,
            Glass,
            LitLetters,
            Beacon,   // a warning lamp's red glass, lit
            // Laid over a room's floor
            Carpet,
            Tile
        };
        Kind kind = Kind::Wall;
        glm::vec3 centre{0.0f};
        glm::vec3 size{1.0f};
        float yaw = 0.0f;
        float bar = 0.0f; // of a pane: how high the bar across it stands, 0 for none

        // The building itself
        bool Structural() const
        {
            return kind == Kind::Floor || kind == Kind::Ceiling || kind == Kind::Wall || kind == Kind::Duct || kind == Kind::Fill ||
                   kind == Kind::Cladding || kind == Kind::Sill || kind == Kind::Roofing || kind == Kind::Foundation ||
                   kind == Kind::RockFloor || kind == Kind::Earth;
        }
    };

    // Something on the building's outside (FacilityLayout::Outside)
    struct Dressing
    {
        enum class Form : uint8_t
        {
            Box,      // size: as a piece's
            Cylinder, // upright: size.x across, size.y tall
            Cone,     // upright, narrowing
            Ball,     // round: size across, tall and deep
            Text,
            Bend,
            // A patch laid on a face, ragged-edged (`shape` its seed), flat
            Patch,
            // A window's glass (FacilityOutside::Pane)
            Pane,
            // What grows, as it grows outside, `tint` its green and `shape` its seed
            Shrub,
            Tuft,
            Sprig,
            // One of the props modelled in Blender (PropKit), `text` its name
            Model
        };
        Form form = Form::Box;
        Piece::Kind kind = Piece::Kind::Kit;
        glm::vec3 centre{0.0f}; // the middle of a box or a cylinder
        glm::vec3 size{1.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        std::string text; // what a Text says
        float from = 0.0f;
        glm::vec3 tint{1.0f};  // a Patch's, at its middle
        uint32_t shape = 0;    // and the seed of its edge, or which of the building's pages a Model carries
        float seen = 110.0f;   // how far off a Model is still drawn
        int fitting = -1;      // the fitting (FacilityLayout::fittings) a plan of the building hangs on
    };

    // How far off what stands in a building is drawn to an eye outside it
    static constexpr float kSeenIndoors = 60.0f;

    // A flight of stairs
    struct Flight
    {
        glm::vec3 foot{0.0f};
        float yaw = 0.0f;
    };

    struct Lamp
    {
        glm::vec3 position{0.0f};
        LightKind kind = LightKind::Ceiling;
        LightMood mood = LightMood::Steady;
        int circuit = 0;
        float range = 0.0f;
        float strength = 1.0f;
        // The room it is in, or the straight run of corridor
        glm::vec3 boundsMin{0.0f};
        glm::vec3 boundsMax{0.0f};
        // A doorway's share of another lamp, with no fitting
        int spillOf = -1;
        int copyOf = -1;
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
    };

    // A lift's shaft (FacilityLayout::Stairwell::Way::Lift), in the world, for Lifts to run
    struct Lift
    {
        glm::vec3 centre{0.0f};
        glm::vec3 out{0.0f, 0.0f, 1.0f}; // flat and unit length
        std::vector<float> stops;
        int lowest = 0;                  // the building's floor its lowest stop is on
        int ground = 0;                  // and its ground floor, for naming them
        int building = 0;                // which of a site's buildings (SiteMap's)
        int lamp = -1;                   // the light in its car (LevelLights, SiteMap's)
    };

    // Everything the facility is, without an engine
    struct Blueprint
    {
        std::vector<Piece> pieces;
        std::vector<Dressing> dressing;
        // Inside, the rooms' furnishing in its detail (FacilityFurniture)
        std::vector<Dressing> furnishing;
        // What fills each window open through the wall (FacilityOutside::Windows)
        std::vector<Piece> panes;
        // In each window inside (FacilityLayout::Window)
        std::vector<Piece> indoorPanes;
        std::vector<Flight> flights;
        // Up through the hatches, in the world
        std::vector<Ladder> ladders;
        std::vector<Lift> lifts;
        std::vector<Lamp> lamps;
        WorldObjects::Placements placements;
        // Shaped things, not boxes (FacilityRuin's broken concrete)
        struct Shape
        {
            Piece::Kind kind = Piece::Kind::Rubble;
            MeshData mesh;
            bool solid = false;
        };
        std::vector<Shape> shapes;
        // The vestibules of its ways out through airlocks
        struct Vestibule
        {
            glm::vec3 min{0.0f};
            glm::vec3 max{0.0f};
            size_t inner = 0;
            size_t outer = 0;
            glm::vec2 inward{0.0f};
        };
        std::vector<Vestibule> vestibules;
        // The inside of every one of them, and of the clean rooms' own: nothing is left lying there
        std::vector<std::pair<glm::vec3, glm::vec3>> locks;
        // Every place to sit down, the top of its seat, facing its -z
        struct Seat
        {
            glm::vec3 at{0.0f};
            glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
            float high = 0.45f; // over the floor
        };
        std::vector<Seat> seats;
        glm::vec3 spawn{0.0f};
        float spawnYaw = 0.0f;
    };

    static constexpr int kSteps = 18;
    static constexpr float kStepRun = 0.28f;
    // As wide as the stairwell (a cell) inside its walls
    static constexpr float kStairWidth = FacilityLayout::kCell - 0.22f;

    static Blueprint Draw(const FacilityLayout& layout);

    // A window's glass, out or in: in a wall running along x (at z = plane) or along z (at x = plane), a to b along it, low to high
    struct WindowSpan
    {
        bool alongX = false;
        float plane = 0.0f;
        float a = 0.0f;
        float b = 0.0f;
        float low = 0.0f;
        float high = 0.0f;
    };
    static std::vector<WindowSpan> WindowSpans(const FacilityLayout& layout);
    // Whether a box (in the world, lo to hi) by a wall stands over any of them
    static bool OverWindow(const std::vector<WindowSpan>& spans, const glm::vec3& lo, const glm::vec3& hi);
    static const Material& PartMaterial(Piece::Kind kind);

    // Where a point given in cells, on a floor, is in the world, at that floor's level
    static glm::vec3 ToWorld(int floor, glm::vec2 cells);
    static glm::vec3 ToWorld(const FacilityLayout& layout, int floor, glm::vec2 cells);
    // A moon pool's hole (FacilityLayout::moonPool)
    static constexpr float kPoolHalf = 1.1f;
    static constexpr float kPoolWater = 0.35f;
    // Where something the plan put against a wall stands, at the foot of it
    static glm::vec3 PlacedAgainstWall(const FacilityLayout& layout, const FacilityLayout::Placed& thing, float depth);
    // Just outside one of a building's ways out, `distance` metres beyond its outer wall, at ground level
    // What a floor, and a room, are called on the signs
    static std::string FloorLabel(const FacilityLayout& layout, int floor);
    static std::string RoomNumber(const FacilityLayout& layout, int room);
    static std::string RoomName(const FacilityLayout::Room& room);
    static glm::vec3 ExitOutside(const FacilityLayout& layout, const FacilityLayout::Exit& exit, float distance);
    // What its outside is made of, as drawn
    static Material OutsideOf(const FacilityLayout::Outside& look, Piece::Kind kind);

    // Replaces whatever facility was built before with the one planned from `seed`
    void Build(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    // Or with a building already planned
    void Build(FacilityLayout layout, uint32_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
               LevelLights* lights, const std::string& prefix = {}, uint32_t structure = 0);
    // What of a building can be worked out off the main thread, for Build after it
    struct Prepared;
    static std::shared_ptr<Prepared> Prepare(const FacilityLayout& layout);
    // The hole through its wall at a way out torn open, level with its outer face
    static HullTear TornWay(const FacilityLayout& layout, const FacilityLayout::Exit& exit);
    void Build(FacilityLayout layout, uint32_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights,
               const std::string& prefix, uint32_t structure, std::shared_ptr<Prepared> prepared);
    void Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights);
    // Its screens and whatever else glows on its things dark while none of its lamps' circuits are live
    void ShowPower(Scene& scene, const LevelLights& lights);

    // What a bunker's earth over its roof is drawn in (Kind::Earth)
    void SetEarth(const Material& material) { m_earth = material; m_hasEarth = true; }
    bool Built() const { return m_built; }
    uint16_t Seed() const { return m_seed; }
    const FacilityLayout& Layout() const { return m_layout; }
    const WorldObjects::Placements& Placements() const { return m_placements; }
    glm::vec3 Spawn() const { return m_spawn; }
    const std::vector<Ladder>& Ladders() const { return m_ladders; }
    // A window's glass, and whether it is still in it
    struct Glass
    {
        BodyHandle body;
        glm::vec3 centre{0.0f};
        glm::vec3 size{1.0f}; // thin the way through it
        // The sheet drawn, where it is not the solid one
        glm::vec3 sheetAt{0.0f};
        glm::vec2 sheet{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        bool indoor = false;
        bool tough = false; // reinforced: only something huge breaks it
        bool sea = false;   // and nothing does, with the sea behind it
        bool broken = false;
        // What it is made of
        const Material* made = nullptr;
        // The bits lying about once it is broken, and how many of them have come down
        std::vector<glm::vec3> bits;
        size_t lying = 0;
        bool teeth = true; // what is left round the frame, unless more of it still stands
        glm::vec3 Through() const { return size.x < size.z ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f); }
    };
    const std::vector<Glass>& Windows() const { return m_glass; }
    // What runs while there is power, and the sound it makes
    struct Machine
    {
        glm::vec3 at{0.0f};
        const char* sound = "";
    };
    const std::vector<Machine>& Machines() const { return m_machines; }
    int WindowOf(BodyHandle body) const;
    bool IsGlass(BodyHandle body) const { return WindowOf(body) >= 0; }
    // The glass knocked out of a window, most of it the way of `push`
    bool BreakWindow(Scene& scene, PhysicsWorld& physics, int window, const glm::vec3& push);
    // A share of a broken one's bits seen on the floor, all of them until told
    void ShowGlassDown(Scene& scene, int window, float share, bool teeth = true);
    const std::vector<Blueprint::Vestibule>& Vestibules() const { return m_vestibules; }
    const std::vector<Blueprint::Seat>& Seats() const { return m_seats; }
    // Its big solid boxes, which nothing is seen through
    const std::vector<AABB>& Occluders() const { return m_occluders; }
    // Its mirrors
    const std::vector<std::pair<glm::vec3, glm::vec3>>& Mirrors() const { return m_mirrors; }
    const std::vector<Lift>& Lifts() const { return m_lifts; }
    // Its wall clocks put to an hour of the day
    void SetClocks(Scene& scene, float hour) const;
    float SpawnYaw() const { return m_spawnYaw; }

private:
    FacilityLayout m_layout;
    WorldObjects::Placements m_placements;
    glm::vec3 m_spawn{0.0f};
    std::vector<Ladder> m_ladders;
    std::vector<Blueprint::Vestibule> m_vestibules;
    std::vector<Blueprint::Seat> m_seats;
    std::vector<AABB> m_occluders;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_mirrors;
    std::vector<Lift> m_lifts;
    struct Clock
    {
        Entity hour;
        Entity minute;
        glm::quat facing{1.0f, 0.0f, 0.0f, 0.0f};
    };
    std::vector<Clock> m_clocks;
    float m_spawnYaw = 0.0f;
    uint16_t m_seed = 0;
    bool m_built = false;
    Material m_earth;
    bool m_hasEarth = false;
    std::vector<Entity> m_entities;
    // What glows on its things, as made, and the circuits its lamps are on
    struct Glowing
    {
        Entity entity;
        Material lit;
    };
    std::vector<Glowing> m_glowing;
    std::vector<int> m_circuits;
    bool m_glowLit = true;
    bool m_glowFound = false;
    // The meshes it uploaded, given back when it is taken away (MeshLibrary::Release)
    std::vector<MeshHandle> m_meshHandles;
    MeshLibrary* m_meshLibrary = nullptr;
    std::vector<BodyHandle> m_bodies;
    std::vector<Glass> m_glass;
    std::vector<Machine> m_machines;
    // The sheets drawn, those outside and those inside, about `m_glassAt`
    struct Sheets
    {
        MeshHandle mesh;
        Entity entity;
        // The cut edges of what is broken
        MeshHandle cutMesh;
        Entity cutEntity;
    };
    Sheets m_sheets[2];
    glm::vec3 m_glassAt{0.0f};
    MeshData SheetsMesh(bool indoor, bool edges) const;
    void RedrawSheets(Scene& scene, bool indoor);
    // The bolted steel round a reinforced one, about the first window's centre
    void AddClamp(MeshData& mesh, const Glass& glass) const;
    // Its own pages, boards and screens (SitePrints)
    TextureHandle m_prints;
    size_t m_firstLight = 0;
    bool m_hasLights = false;
};

} // namespace pred
