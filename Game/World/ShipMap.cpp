#include "Game/World/ShipMap.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/Cargo.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/LevelLights.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/Outpost.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <vector>
#include <cmath>

namespace pred
{
namespace
{

using namespace ShipSpec;

// The dust past the windows under way: pale blue streaks, glowing, this long at their longest.
const glm::vec3 kDustColour{0.75f, 0.82f, 1.0f};
constexpr float kDustGlow = 2.6f;
constexpr float kDustLength = 3.2f;

// Worn industrial: painted steel, grating underfoot, bare metal where hands and boots have been.
const Material kWall = Material::Diffuse({0.30f, 0.33f, 0.33f}, 0.8f);
const Material kWallDark = Material::Diffuse({0.22f, 0.24f, 0.25f}, 0.85f);
const Material kDeckPlate = Material::Diffuse({0.16f, 0.17f, 0.18f}, 0.9f);
const Material kCeiling = Material::Diffuse({0.21f, 0.22f, 0.23f}, 0.9f);
const Material kBayWall = Material::Diffuse({0.36f, 0.37f, 0.36f}, 0.8f);
const Material kBayDeck = Material::Diffuse({0.20f, 0.21f, 0.21f}, 0.9f);
const Material kFrame = Material::Metal({0.14f, 0.14f, 0.15f}, 0.55f);
const Material kRib = Material::Metal({0.24f, 0.25f, 0.26f}, 0.5f);
const Material kHazardYellow = Material::Diffuse({0.72f, 0.55f, 0.10f}, 0.7f);
const Material kPipe = Material::Metal({0.40f, 0.40f, 0.41f}, 0.45f);
const Material kFurniture = Material::Metal({0.28f, 0.29f, 0.31f}, 0.6f);
const Material kTableTop = Material::Diffuse({0.46f, 0.45f, 0.42f}, 0.6f);
const Material kCushion = Material::Diffuse({0.22f, 0.25f, 0.30f}, 0.95f);
const Material kMattress = Material::Diffuse({0.52f, 0.52f, 0.49f}, 0.95f);
const Material kHullDark = Material::Metal({0.17f, 0.18f, 0.19f}, 0.55f);

Material Glow(const glm::vec3& colour, float strength)
{
    Material material = Material::Diffuse(colour, 0.4f);
    material.emissive = colour * strength;
    return material;
}

const Material kIndicator = Glow({0.2f, 0.9f, 0.4f}, 2.0f);
const Material kReactorGlow = Glow({0.35f, 0.6f, 1.0f}, 1.6f);

// The ship's frame to the world's.
Transform At(const glm::vec3& local, float yawDegrees = 0.0f)
{
    Transform transform;
    transform.position = kOrigin + local;
    transform.rotation = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    return transform;
}

CinePose Pose(const glm::vec3& local, float yawDegrees = 0.0f)
{
    return {kOrigin + local, TurnFromDegrees({0.0f, yawDegrees, 0.0f})};
}

// A gap in a wall: from and to along it, and its bottom and top.
struct Opening
{
    float from = 0.0f;
    float to = 0.0f;
    float bottom = 0.0f;
    float top = 0.0f;
};

// What each of the ship's materials is made of: its surface set, how big it repeats, how much of the set's own colour shows.
// Laid on as the rooms are built (Builder), the first time it is asked for, once the textures are there.
const Material& Laid(const Material& material)
{
    struct Made
    {
        const Material* plain;
        const char* surface;
        float metres;
        float keep;
    };
    static const Made kMade[] = {
        {&kWall, "ship_panel", 10.0f, 0.1f},       {&kWallDark, "hull_dark", 2.5f, 0.3f},       {&kCeiling, "ship_panel", 10.0f, 0.1f},
        {&kBayWall, "bay_panel", 8.0f, 0.2f},       {&kFrame, "hull_dark", 2.0f, 0.3f},          {&kRib, "hull_dark", 2.0f, 0.3f},
        {&kPipe, "pipe_steel", 1.0f, 0.3f},
        {&kFurniture, "locker_metal", 1.5f, 0.2f},  {&kTableTop, "tabletop", 1.0f, 0.3f},        {&kCushion, "fabric_cushion", 0.8f, 0.3f},
        {&kMattress, "fabric_cushion", 0.8f, 0.3f}, {&kHullDark, "hull_dark", 2.0f, 0.3f},
    };
    static std::vector<Material> laid;
    if (laid.empty())
    {
        for (const Made& made : kMade)
        {
            laid.push_back(Surfaces::Apply(*made.plain, made.surface, made.metres, made.keep));
        }
    }
    for (size_t i = 0; i < std::size(kMade); ++i)
    {
        if (kMade[i].plain == &material)
        {
            return laid[i];
        }
    }
    return material;
}

// Everything the ship is built of, in its own frame, into one structure: its pieces are meant to meet.
class Builder
{
public:
    Builder(MapBuilder& map, PhysicsWorld& physics, uint32_t group, std::vector<BodyHandle>& bodies)
        : m_map(map), m_physics(physics), m_group(group), m_bodies(bodies)
    {
    }

    // Solid and drawn, between two corners.
    void Solid(const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material)
    {
        m_map.AddBox(name, At((lo + hi) * 0.5f), glm::abs(hi - lo), Laid(material));
    }
    // Drawn only: what is out of reach, or thin on a wall.
    void Shape(const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material)
    {
        m_map.AddMesh(name, At((lo + hi) * 0.5f), Primitives::Box(glm::abs(hi - lo)), Laid(material), false);
    }
    // Drawn only, and casting no shadow: paint, a screen, a lit panel -- thin things laid on a surface.
    void Decal(const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material)
    {
        m_map.SetShadows(false);
        Shape(name, lo, hi, material);
        m_map.SetShadows(true);
    }
    void ShapeTurned(const char* name, const glm::vec3& centre, const glm::vec3& size, float yawDegrees, const Material& material)
    {
        m_map.AddMesh(name, At(centre, yawDegrees), Primitives::Box(size), Laid(material), false);
    }
    void SolidTurned(const char* name, const glm::vec3& centre, const glm::vec3& size, float yawDegrees, const Material& material)
    {
        m_map.AddBox(name, At(centre, yawDegrees), size, Laid(material));
    }
    // A prop (Cargo) stood at `at`, turned `yawDegrees` about up: drawn, its parts gathered by what they are made of, and
    // solid as the box round it.
    void Prop(const char* name, const ModelAsset& prop, const glm::vec3& at, float yawDegrees)
    {
        for (const auto& [material, mesh] : Cargo::Drawn(prop))
        {
            m_map.AddMesh(name, At(at, yawDegrees), mesh, material, false);
        }
        glm::vec3 lo;
        glm::vec3 hi;
        Cargo::Bounds(prop, lo, hi);
        const glm::vec3 middle = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f)) * ((lo + hi) * 0.5f);
        const BodyHandle body = m_physics.CreateBox(glm::max((hi - lo) * 0.5f, glm::vec3(0.01f)), At(at + middle, yawDegrees), BodyMotion::Static);
        m_physics.SetOverlapGroup(body, m_group);
        m_bodies.push_back(body);
    }
    // Solid only: the glass in a window, which is not drawn, or the hull's skin outside (HullModel draws it).
    void Barrier(const glm::vec3& lo, const glm::vec3& hi)
    {
        const BodyHandle body = m_physics.CreateBox(glm::abs(hi - lo) * 0.5f, At((lo + hi) * 0.5f), BodyMotion::Static);
        m_physics.SetOverlapGroup(body, m_group);
        // Glass, or the hull from outside: metal underfoot.
        m_physics.SetTag(body, Surfaces::StepOfSet("", true));
        m_bodies.push_back(body);
    }

    // A wall running across the ship (along x) between z0 and z1, and one running along it (along z) between x0 and x1,
    // with gaps in it: doorways from the floor, windows with a sill.
    void WallX(const char* name, float x0, float x1, float z0, float z1, float y0, float y1, std::vector<Opening> gaps, const Material& material)
    {
        Wall(name, x0, x1, y0, y1, std::move(gaps), material, [&](float a, float b, float lo, float hi)
             { return std::pair{glm::vec3(a, lo, z0), glm::vec3(b, hi, z1)}; });
    }
    void WallZ(const char* name, float z0, float z1, float x0, float x1, float y0, float y1, std::vector<Opening> gaps, const Material& material)
    {
        Wall(name, z0, z1, y0, y1, std::move(gaps), material, [&](float a, float b, float lo, float hi)
             { return std::pair{glm::vec3(x0, lo, a), glm::vec3(x1, hi, b)}; });
    }

private:
    template <typename Corners>
    void Wall(const char* name, float from, float to, float y0, float y1, std::vector<Opening> gaps, const Material& material, Corners corners)
    {
        std::sort(gaps.begin(), gaps.end(), [](const Opening& a, const Opening& b) { return a.from < b.from; });
        const auto piece = [&](float a, float b, float lo, float hi)
        {
            if (b - a < 0.005f || hi - lo < 0.005f)
            {
                return;
            }
            const auto [low, high] = corners(a, b, lo, hi);
            Solid(name, low, high, material);
        };
        float at = from;
        for (const Opening& gap : gaps)
        {
            piece(at, gap.from, y0, y1);
            piece(gap.from, gap.to, y0, gap.bottom);
            piece(gap.from, gap.to, gap.top, y1);
            at = gap.to;
        }
        piece(at, to, y0, y1);
    }

    MapBuilder& m_map;
    PhysicsWorld& m_physics;
    uint32_t m_group = 0;
    std::vector<BodyHandle>& m_bodies;
};

// --- The layout, in the ship's frame ------------------------------------------------------------------------------
//
// Inside faces of walls, along the spine (z, bow at -z) and across it (x). Walls are kWall thick, outside these faces.
constexpr float kTop = 2.7f;      // the crew sections' ceilings
constexpr float kRoof = 3.0f;     // and the top of the roof over them
constexpr float kBayTop = 5.6f;   // the bay's ceiling
constexpr float kBayRoof = 5.95f;
constexpr float kSlab = 0.5f;     // the floor's thickness, under y = 0
constexpr float kWallT = 0.25f;
constexpr float kDoorTop = 2.2f;
constexpr float kDoorHalf = 0.7f;
constexpr float kHalf = 3.4f;     // the crew sections, inside, either side of the middle
constexpr float kBayHalf = 5.4f;  // the bay
constexpr float kNose = -17.0f;      // the cockpit's front wall
constexpr float kOpsFront = -11.5f;  // cockpit | ops room
constexpr float kCrewFront = -4.0f;  // ops room | crew section
constexpr float kBayFront = 3.5f;    // crew section | bay
constexpr float kBayBack = 19.5f;    // bay | engine room
constexpr float kStern = 24.5f;      // the engine room's back wall
// The corridor down the crew section, between the bunks and the gear room.
constexpr float kCorridor = 0.8f;
// The boarding airlock's chamber, against the ops room's port wall round the hatch: its inboard wall (the middle of it), its
// forward and aft walls, and the inner door through the inboard wall, in line with the hatch.
constexpr float kLockWall = -2.0f;
constexpr float kLockWallT = 0.2f;
constexpr float kLockFore = -8.4f;
constexpr float kLockAft = -5.2f;
constexpr float kLockWallsT = 0.1f;
constexpr float kInnerFrom = -7.45f;
constexpr float kInnerTo = -6.35f;
constexpr float kInnerSlide = kInnerTo - kInnerFrom + 0.06f;
constexpr float kPartition = 0.1f;
constexpr float kSideDoorFrom = -1.6f;
constexpr float kSideDoorTo = -0.4f;
// The bay doors in the bay's floor (BayDoorsModel: nine metres across, fourteen long).
constexpr float kDoorsHalfX = 4.5f;
constexpr float kDoorsFront = 4.5f;
constexpr float kDoorsBack = 18.5f;
// The boarding stair, which slides straight out of a slot in the port side under the door: the top of its landing (a step down
// from the door's sill, so folded flat everything of it is under the floor), how far it reaches either side of the door, the
// line its rails fold about (on lugs just outside its sides, a little over it), and the slot round it all, shut by a flap.
constexpr float kStairTop = -0.2f;
constexpr float kStairWide = 0.25f;
constexpr float kStairPivot = 0.06f;
constexpr float kStairSlotLow = kStairTop - 0.3f;
constexpr float kStairSlotTop = kStairTop + 0.11f;
constexpr float kStairSlotFrom = KestrelStation::kAirlockFrom - kStairWide - 0.12f;
constexpr float kStairSlotTo = KestrelStation::kAirlockTo + kStairWide + 0.12f;
// The port side's skin there (the body's side, HullModel), which the flap sits in.
constexpr float kPortSkin = -(kHalf + kWallT + 0.25f);
// The circuit the outpost's lamps are on, round the rooms; and the one lamps not wanted where the ship
// stands now are put on, never lit.
constexpr int kFieldCircuit = 9001;
constexpr int kSpareFieldCircuit = 9003;
// As many lamps as the outpost with the most has.
constexpr size_t kFieldLamps = Outpost::kMaxLamps;
// The cockpit's windows: ahead, and either side.
constexpr Opening kWindscreen{-2.4f, 2.4f, 0.95f, 2.15f};
constexpr Opening kSideWindow{-16.3f, -13.0f, 1.0f, 2.1f};
// The two screens on the ops room's forward wall, either side of the door.
constexpr float kScreenX = 2.05f;
constexpr float kScreenWidth = 2.4f;
constexpr float kScreenY = 1.55f;

void BuildStructure(Builder& b)
{
    const float outer = kHalf + kWallT;
    const float bayOuter = kBayHalf + kWallT;
    // --- Floors and roofs ---------------------------------------------------------------------------------------
    // Tread plate underfoot, the bay's worn darker.
    const Material deck = Surfaces::Apply(kDeckPlate, "deck_plate", 1.6f, 0.6f);
    const Material bayDeck = Surfaces::Apply(kBayDeck, "deck_plate", 1.6f, 0.6f);
    b.Solid("ship_deck", {-outer, -kSlab, kNose - kWallT}, {outer, 0.0f, kBayFront - kWallT}, deck);
    b.Solid("ship_deck", {-bayOuter, -kSlab, kBayFront - kWallT}, {bayOuter, 0.0f, kDoorsFront}, bayDeck);
    b.Solid("ship_deck", {-bayOuter, -kSlab, kDoorsBack}, {bayOuter, 0.0f, kBayBack + kWallT}, bayDeck);
    b.Solid("ship_deck", {-bayOuter, -kSlab, kDoorsFront}, {-kDoorsHalfX, 0.0f, kDoorsBack}, bayDeck);
    b.Solid("ship_deck", {kDoorsHalfX, -kSlab, kDoorsFront}, {bayOuter, 0.0f, kDoorsBack}, bayDeck);
    b.Solid("ship_deck", {-outer, -kSlab, kBayBack + kWallT}, {outer, 0.0f, kStern + kWallT}, deck);
    b.Solid("ship_roof", {-outer, kTop, kNose - kWallT}, {outer, kRoof, kBayFront - kWallT}, kCeiling);
    b.Solid("ship_roof", {-bayOuter, kBayTop, kBayFront - kWallT}, {bayOuter, kBayRoof, kBayBack + kWallT}, kCeiling);
    b.Solid("ship_roof", {-outer, kTop, kBayBack + kWallT}, {outer, kRoof, kStern + kWallT}, kCeiling);
    // And what anybody up on top stands on: the hull's roof (HullModel) is over the rooms' -- 0.35 m over the body's, a
    // quarter over the bay's -- and the rooms' roofs were all there was to stand on, sunk in to the knees. Its flats, just
    // under the skin, inside the bevels at its edges.
    {
        const float skin = 0.06f;
        const float body = outer + 0.25f - 0.5f;
        const float bay = bayOuter + 0.3f - 0.4f;
        const float bayFront = kBayFront - kWallT - skin;
        const float bayBack = kBayBack + kWallT + skin;
        b.Barrier({-body, kRoof, kOpsFront}, {body, kRoof + 0.33f, bayFront});
        b.Barrier({-bay, kBayRoof, bayFront}, {bay, kBayRoof + 0.23f, bayBack});
        b.Barrier({-body, kRoof, bayBack}, {body, kRoof + 0.33f, kStern + kWallT + skin + 0.1f});
    }

    // --- The outside walls of the crew sections and the engine room -------------------------------------------------
    b.WallX("ship_wall", -outer, outer, kNose - kWallT, kNose, 0.0f, kTop, {kWindscreen}, kWall);
    b.Barrier({kWindscreen.from, kWindscreen.bottom, kNose - kWallT}, {kWindscreen.to, kWindscreen.top, kNose});
    // The nose outside (HullModel: the chin under the windscreen, tapering forward, and the brow over it), solid in steps
    // to anybody outside walking into it.
    {
        const float skin = 0.06f;
        const float side = outer + skin;
        const float belly = -kSlab - 0.4f;
        const float top = kRoof + 0.06f;
        const float face = kNose - kWallT - skin;
        const int steps = 4;
        for (int i = 0; i < steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float half = side + (1.6f - side) * t;
            const float low = belly + (-0.2f - belly) * t;
            const float high = (kWindscreen.bottom - 0.05f) + (0.5f - (kWindscreen.bottom - 0.05f)) * t;
            b.Barrier({-half, low, face - 2.8f * (t + 1.0f / static_cast<float>(steps))}, {half, high, face - 2.8f * t});
        }
        b.Barrier({-2.6f, kWindscreen.top + 0.15f, face - 1.0f}, {2.6f, top, face});
    }
    for (const float side : {-1.0f, 1.0f})
    {
        const float x0 = side < 0.0f ? -outer : kHalf;
        const float x1 = side < 0.0f ? -kHalf : outer;
        // To port, the boarding door, out of the ops room (KestrelStation's stair meets it at a hub).
        std::vector<Opening> gaps{kSideWindow};
        if (side < 0.0f)
        {
            gaps.push_back({KestrelStation::kAirlockFrom, KestrelStation::kAirlockTo, 0.0f, kDoorTop});
        }
        b.WallZ("ship_wall", kNose, kBayFront - kWallT, x0, x1, 0.0f, kTop, gaps, kWall);
        b.Barrier({x0, kSideWindow.bottom, kSideWindow.from}, {x1, kSideWindow.top, kSideWindow.to});
        b.Solid("ship_wall", {x0, 0.0f, kBayBack + kWallT}, {x1, kTop, kStern}, kWall);
    }
    b.Solid("ship_wall", {-outer, 0.0f, kStern}, {outer, kTop, kStern + kWallT}, kWall);
    // The window frames: mullions, so it reads as a window rather than a hole.
    for (const float x : {-1.2f, 1.2f})
    {
        b.Shape("ship_mullion", {x - 0.05f, kWindscreen.bottom, kNose - kWallT}, {x + 0.05f, kWindscreen.top, kNose}, kFrame);
    }
    for (const float x : {-outer, kHalf})
    {
        b.Shape("ship_mullion", {x, kSideWindow.bottom, -14.7f}, {x + kWallT, kSideWindow.top, -14.6f}, kFrame);
    }

    // --- Bulkheads between the sections, a door through each in the middle --------------------------------------
    const Opening door{-kDoorHalf, kDoorHalf, 0.0f, kDoorTop};
    b.WallX("ship_bulkhead", -kHalf, kHalf, kOpsFront - kWallT * 0.5f, kOpsFront + kWallT * 0.5f, 0.0f, kTop, {door}, kWallDark);
    b.WallX("ship_bulkhead", -kHalf, kHalf, kCrewFront - kWallT * 0.5f, kCrewFront + kWallT * 0.5f, 0.0f, kTop, {door}, kWallDark);
    b.WallX("ship_bulkhead", -bayOuter, bayOuter, kBayFront - kWallT, kBayFront, 0.0f, kBayTop, {door}, kBayWall);
    b.WallX("ship_bulkhead", -bayOuter, bayOuter, kBayBack, kBayBack + kWallT, 0.0f, kBayTop, {door}, kBayWall);

    // --- The crew section's corridor, between the bunks and the gear room -------------------------------------------
    const Opening sideDoor{kSideDoorFrom, kSideDoorTo, 0.0f, kDoorTop};
    b.WallZ("ship_partition", kCrewFront + kWallT * 0.5f, kBayFront - kWallT, -kCorridor - kPartition, -kCorridor, 0.0f, kTop, {sideDoor}, kWall);
    b.WallZ("ship_partition", kCrewFront + kWallT * 0.5f, kBayFront - kWallT, kCorridor, kCorridor + kPartition, 0.0f, kTop, {sideDoor}, kWall);

    // --- The bay: its walls, ribs down them and girders over it ---------------------------------------------------
    for (const float side : {-1.0f, 1.0f})
    {
        const float x0 = side < 0.0f ? -bayOuter : kBayHalf;
        const float x1 = side < 0.0f ? -kBayHalf : bayOuter;
        b.Solid("ship_bay_wall", {x0, 0.0f, kBayFront}, {x1, kBayTop, kBayBack}, kBayWall);
        for (float z = kBayFront + 2.0f; z < kBayBack - 1.0f; z += 3.5f)
        {
            const float r0 = side < 0.0f ? -kBayHalf : kBayHalf - 0.2f;
            b.Solid("ship_bay_rib", {r0, 0.0f, z - 0.15f}, {r0 + 0.2f, kBayTop, z + 0.15f}, kRib);
            if (side < 0.0f)
            {
                b.Shape("ship_bay_girder", {-kBayHalf + 0.2f, kBayTop - 0.4f, z - 0.12f}, {kBayHalf - 0.2f, kBayTop, z + 0.12f}, kRib);
            }
        }
    }
    // Yellow round the doors, for where not to stand.
    for (float x = -kDoorsHalfX - 0.35f; x < kDoorsHalfX + 0.35f - 0.01f; x += 0.7f)
    {
        const float to = std::min(x + 0.7f, kDoorsHalfX + 0.35f);
        b.Decal("ship_hazard", {x, 0.0f, kDoorsFront - 0.35f}, {to, 0.012f, kDoorsFront}, kHazardYellow);
        b.Decal("ship_hazard", {x, 0.0f, kDoorsBack}, {to, 0.012f, kDoorsBack + 0.35f}, kHazardYellow);
    }
    for (float z = kDoorsFront; z < kDoorsBack - 0.01f; z += 0.7f)
    {
        const float to = std::min(z + 0.7f, kDoorsBack);
        b.Decal("ship_hazard", {-kDoorsHalfX - 0.35f, 0.0f, z}, {-kDoorsHalfX, 0.012f, to}, kHazardYellow);
        b.Decal("ship_hazard", {kDoorsHalfX, 0.0f, z}, {kDoorsHalfX + 0.35f, 0.012f, to}, kHazardYellow);
    }
    // The shaft through the belly under the doors, lined.
    b.Shape("ship_bay_shaft", {-kDoorsHalfX - 0.05f, -0.9f, kDoorsFront}, {-kDoorsHalfX, -kSlab, kDoorsBack}, kHullDark);
    b.Shape("ship_bay_shaft", {kDoorsHalfX, -0.9f, kDoorsFront}, {kDoorsHalfX + 0.05f, -kSlab, kDoorsBack}, kHullDark);
}

// Conduit along a wall at a height, from one end to the other.
void Conduit(Builder& b, const glm::vec3& from, const glm::vec3& to, float thickness)
{
    const glm::vec3 lo = glm::min(from, to) - glm::vec3(thickness * 0.5f);
    const glm::vec3 hi = glm::max(from, to) + glm::vec3(thickness * 0.5f);
    b.Shape("ship_conduit", lo, hi, kPipe);
}

// A chair facing `yaw` (degrees; 0 faces -z), on the floor.
void Chair(Builder& b, float x, float z, float yaw)
{
    b.SolidTurned("ship_chair_seat", {x, 0.23f, z}, {0.46f, 0.46f, 0.46f}, yaw, kFurniture);
    const float r = glm::radians(yaw);
    const glm::vec3 back{std::sin(r) * 0.21f, 0.0f, std::cos(r) * 0.21f};
    b.ShapeTurned("ship_chair_back", glm::vec3(x, 0.72f, z) + back, {0.46f, 0.52f, 0.05f}, yaw, kCushion);
    b.ShapeTurned("ship_chair_cushion", {x, 0.475f, z}, {0.42f, 0.03f, 0.42f}, yaw, kCushion);
}

void BuildRooms(Builder& b)
{
    // --- The cockpit: the helm under the windscreen, two seats at it, the overhead panel --------------------------
    b.Solid("ship_helm", {-2.9f, 0.0f, kNose}, {2.9f, 0.75f, kNose + 0.8f}, kFurniture);
    // Two screens either side of the helm's own, the game's (Panels), as are the stations' and the walls'.
    for (const float x : {-1.1f, 1.1f})
    {
        Chair(b, x, kNose + 1.9f, 0.0f);
    }
    b.Shape("ship_overhead", {-1.6f, kTop - 0.18f, kNose + 0.6f}, {1.6f, kTop, kNose + 2.4f}, kFrame);
    for (float x = -1.4f; x < 1.5f; x += 0.4f)
    {
        b.Decal("ship_overhead_light", {x, kTop - 0.185f, kNose + 1.4f}, {x + 0.05f, kTop - 0.18f, kNose + 1.45f}, kIndicator);
    }
    // A station either side behind the seats.
    for (const float side : {-1.0f, 1.0f})
    {
        const float x0 = side < 0.0f ? -kHalf : kHalf - 0.6f;
        b.Solid("ship_station", {x0, 0.0f, -12.9f}, {x0 + 0.6f, 0.85f, -11.75f}, kFurniture);
    }

    // --- The ops room: the navigation table in the middle (the game's console), the screens ahead, a galley and a bench
    // (The two screens ahead are housed by the game, ScreenHousing, as every screen is.)
    b.Solid("ship_counter", {-kHalf, 0.0f, -11.0f}, {-kHalf + 0.65f, 0.9f, -8.6f}, kFurniture);
    b.Solid("ship_counter_top", {-kHalf, 0.9f, -11.05f}, {-kHalf + 0.7f, 0.94f, -8.55f}, kTableTop);
    // (Short of the front wall, so it does not hide the port screen's edge from the seats -- FIX 755.)
    b.Solid("ship_cupboard", {-kHalf, 1.55f, -10.2f}, {-kHalf + 0.4f, 2.3f, -8.6f}, kFurniture);
    b.Shape("ship_coffee", {-kHalf + 0.1f, 0.94f, -10.6f}, {-kHalf + 0.5f, 1.38f, -10.25f}, kFrame);
    b.Decal("ship_coffee_light", {-kHalf + 0.5f, 1.25f, -10.5f}, {-kHalf + 0.52f, 1.28f, -10.46f}, kIndicator);
    // The terminal's desk, under its screen on the starboard wall (OpsTerminal): a cabinet and its top.
    b.Solid("ship_terminal_desk", {kHalf - 0.55f, 0.0f, -10.0f}, {kHalf, 0.88f, -8.4f}, kFurniture);
    b.Solid("ship_terminal_desk_top", {kHalf - 0.6f, 0.88f, -10.05f}, {kHalf, 0.92f, -8.35f}, kTableTop);
    b.Solid("ship_bench", {kHalf - 0.45f, 0.0f, -6.9f}, {kHalf, 0.45f, -4.4f}, kFurniture);
    b.Solid("ship_table", {kHalf - 1.2f, 0.0f, -6.4f}, {kHalf - 0.6f, 0.72f, -4.9f}, kFrame);
    b.Solid("ship_table_top", {kHalf - 1.25f, 0.72f, -6.45f}, {kHalf - 0.55f, 0.76f, -4.85f}, kTableTop);
    b.Decal("ship_mug", {kHalf - 1.0f, 0.76f, -5.5f}, {kHalf - 0.9f, 0.86f, -5.4f}, kHazardYellow);
    // The boarding airlock's chamber round the hatch: its inboard wall with the inner door through it, and its ends.
    b.WallZ("ship_lock_wall", kLockFore - kLockWallsT, kLockAft + kLockWallsT, kLockWall - kLockWallT * 0.5f, kLockWall + kLockWallT * 0.5f, 0.0f, kTop,
            {{kInnerFrom, kInnerTo, 0.0f, kDoorTop}}, kWall);
    b.WallX("ship_lock_wall", -kHalf, kLockWall - kLockWallT * 0.5f, kLockFore - kLockWallsT, kLockFore, 0.0f, kTop, {}, kWall);
    b.WallX("ship_lock_wall", -kHalf, kLockWall - kLockWallT * 0.5f, kLockAft, kLockAft + kLockWallsT, 0.0f, kTop, {}, kWall);
    // A screen on the port wall, aft of the boarding door; and the door's lamp over it and its control beside it.
    b.Decal("ship_airlock_lamp", {-kHalf, kDoorTop + 0.08f, KestrelStation::kAirlockFrom + 0.45f}, {-kHalf + 0.03f, kDoorTop + 0.18f,
                                                                                                      KestrelStation::kAirlockTo - 0.45f},
            Glow({1.0f, 0.45f, 0.12f}, 2.0f));
    Conduit(b, {kHalf - 0.1f, kTop - 0.2f, -11.3f}, {kHalf - 0.1f, kTop - 0.2f, -4.2f}, 0.12f);

    // --- The bunks, to port of the corridor -------------------------------------------------------------------------
    {
        int bunk = 0;
        for (const auto& [z0, z1] : {std::pair{-3.75f, -1.75f}, std::pair{1.1f, 3.1f}})
        {
            // Just inside the bunk's ends, so no face of a post lies on one of the bunk's.
            for (const float zp : {z0 + 0.05f, z1 - 0.05f})
            {
                b.Shape("ship_bunk_post", {-kHalf + 0.02f, 0.0f, zp - 0.03f}, {-kHalf + 0.08f, 2.3f, zp + 0.03f}, kFrame);
                b.Shape("ship_bunk_post", {-kHalf + 0.9f, 0.0f, zp - 0.03f}, {-kHalf + 0.96f, 2.3f, zp + 0.03f}, kFrame);
            }
            for (const float level : {0.35f, 1.45f})
            {
                b.Solid("ship_bunk", {-kHalf, level, z0}, {-kHalf + 0.97f, level + 0.12f, z1}, kFrame);
                b.Shape("ship_mattress", {-kHalf + 0.07f, level + 0.12f, z0 + 0.05f}, {-kHalf + 0.92f, level + 0.28f, z1 - 0.05f}, kMattress);
                const float hue = static_cast<float>((bunk * 3 + static_cast<int>(level * 2.0f)) % 5) / 5.0f;
                const Material blanket = Material::Diffuse({0.22f + 0.2f * hue, 0.26f + 0.06f * (1.0f - hue), 0.32f - 0.12f * hue}, 0.95f);
                b.Shape("ship_blanket", {-kHalf + 0.05f, level + 0.28f, z0 + 0.1f}, {-kHalf + 0.94f, level + 0.33f, z1 - 0.55f}, blanket);
                b.Shape("ship_pillow", {-kHalf + 0.17f, level + 0.28f, z1 - 0.5f}, {-kHalf + 0.82f, level + 0.4f, z1 - 0.12f}, kMattress);
            }
            {
                static const glm::vec3 kBags[] = {{0.17f, 0.19f, 0.12f}, {0.06f, 0.06f, 0.07f}, {0.08f, 0.1f, 0.16f}};
                b.Prop("ship_bag", Cargo::Duffel(kBags[bunk % 3]), {-kHalf + 0.33f, 0.0f, z0 + 0.6f + static_cast<float>(bunk % 2) * 0.4f},
                       88.0f + static_cast<float>(bunk % 3) * 3.0f);
            }
            ++bunk;
        }
        // A footlocker under the door's far side, and the light switch's panel.
        b.Prop("ship_footlocker", Cargo::HardCase({1.0f, 0.45f, 0.7f}, {0.14f, 0.16f, 0.1f}), {-1.5f, 0.0f, 2.85f}, 180.0f);
        Conduit(b, {-kHalf + 0.06f, kTop - 0.15f, -3.8f}, {-kHalf + 0.06f, kTop - 0.15f, 3.2f}, 0.1f);
    }

    // --- The gear room, to starboard: the loadout locker straight ahead through its door, a bench, lockers ------------
    // The loadout locker, taller than the lockers beside it, with its screen (the game's: LoadoutLocker) and a hazard line
    // on the floor in front of it. The one thing in the room that looks like it is for something.
    b.Solid("ship_loadout", {kHalf - 0.55f, 0.0f, -1.85f}, {kHalf, 2.4f, -0.15f}, kFurniture);
    b.Decal("ship_loadout_shelf", {kHalf - 0.75f, 0.95f, -1.7f}, {kHalf - 0.55f, 1.0f, -0.3f}, kFrame);
    for (const float z : {-1.9f, -0.1f})
    {
        b.Decal("ship_loadout_line", {kHalf - 1.6f, 0.0f, z - 0.04f}, {kHalf - 0.55f, 0.004f, z + 0.04f}, kHazardYellow);
    }
    b.Decal("ship_loadout_line", {kHalf - 1.68f, 0.0f, -1.9f}, {kHalf - 1.6f, 0.004f, -0.1f}, kHazardYellow);
    b.Solid("ship_bench", {kCorridor + kPartition + 0.2f, 0.0f, kCrewFront + kWallT * 0.5f}, {kHalf - 0.1f, 0.9f, kCrewFront + 0.7f}, kFurniture);
    b.Solid("ship_bench_top", {kCorridor + kPartition + 0.15f, 0.9f, kCrewFront + kWallT * 0.5f}, {kHalf - 0.05f, 0.92f, kCrewFront + 0.75f},
            kTableTop);
    b.Solid("ship_rack", {kCorridor + kPartition + 0.4f, 1.3f, kCrewFront + kWallT * 0.5f}, {kHalf - 0.4f, 2.2f, kCrewFront + 0.3f}, kWallDark);
    Conduit(b, {kHalf - 0.06f, kTop - 0.15f, -3.8f}, {kHalf - 0.06f, kTop - 0.15f, 3.2f}, 0.12f);

    // --- The bay: cargo against the walls aft, out of the way of the doors, and a panel ---------------------------------
    // Crates stacked against the wall aft to port, a hard case in front of them; drums and a rack of gas bottles to starboard.
    b.Prop("ship_crate", Cargo::PlasticCrate({1.1f, 0.62f, 0.7f}, {0.2f, 0.23f, 0.15f}), {-kBayHalf + 0.4f, 0.0f, kBayBack - 0.65f}, 90.0f);
    b.Prop("ship_crate", Cargo::PlasticCrate({1.1f, 0.62f, 0.7f}, {0.12f, 0.13f, 0.14f}), {-kBayHalf + 0.4f, 0.632f, kBayBack - 0.68f}, 92.0f);
    b.Prop("ship_case", Cargo::HardCase({0.75f, 0.5f, 0.55f}, {0.1f, 0.11f, 0.1f}), {-kBayHalf + 0.38f, 0.0f, kBayBack - 1.75f}, 90.0f);
    b.Prop("ship_drum", Cargo::Drum({0.06f, 0.12f, 0.3f}), {kBayHalf - 0.38f, 0.0f, kBayBack - 0.35f}, 20.0f);
    b.Prop("ship_drum", Cargo::Drum({0.06f, 0.12f, 0.3f}), {kBayHalf - 0.38f, 0.0f, kBayBack - 0.96f}, 75.0f);
    b.Prop("ship_gas", Cargo::GasRack(2, {0.1f, 0.3f, 0.12f}), {kBayHalf - 0.25f, 0.0f, kBayBack - 1.65f}, -90.0f);
    // Between two of the wall's ribs; the conduit along the other wall in front of them.
    Conduit(b, {kBayHalf - 0.4f, 1.2f, kBayFront + 0.3f}, {kBayHalf - 0.4f, 1.2f, kBayBack - 2.0f}, 0.18f);

    // --- The engine room: the reactor in the middle, its glow through a band round it, and the machinery round it ------
    b.Solid("ship_reactor", {-0.8f, 0.0f, 21.2f}, {0.8f, 2.4f, 22.8f}, kRib);
    b.Decal("ship_reactor_band", {-0.82f, 1.1f, 21.18f}, {0.82f, 1.4f, 22.82f}, kReactorGlow);
    for (const float side : {-1.0f, 1.0f})
    {
        const float x0 = side < 0.0f ? -kHalf : kHalf - 0.7f;
        b.Solid("ship_machinery", {x0, 0.0f, 20.3f}, {x0 + 0.7f, 1.6f, 23.9f}, kFurniture);
        b.Decal("ship_machinery_light", {x0 + (side < 0.0f ? 0.7f : -0.01f), 1.2f, 21.5f}, {x0 + (side < 0.0f ? 0.71f : 0.0f), 1.3f, 21.6f},
                kIndicator);
        Conduit(b, {side * (kHalf - 0.1f), kTop - 0.2f, kBayBack + 0.4f}, {side * (kHalf - 0.1f), kTop - 0.2f, kStern - 0.2f}, 0.16f);
    }
    Conduit(b, {0.0f, 2.4f, 22.0f}, {0.0f, kTop - 0.01f, 22.0f}, 0.3f);
}

void BuildLamps(Scene& scene, MeshLibrary& meshes, LevelLights& lights, std::vector<int>& bayFloods)
{
    const glm::vec3 down{0.0f, -1.0f, 0.0f};
    bayFloods.clear();
    const auto lamp = [&](LightKind kind, const glm::vec3& at, const glm::vec3& a, const glm::vec3& b, float range,
                          const glm::vec3& direction = glm::vec3(0.0f, -1.0f, 0.0f))
    {
        const int index = lights.Add(scene, meshes, kind, LightMood::Steady, kOrigin + at, direction, 0, 0, range);
        lights.Bound(index, kOrigin + a, kOrigin + b);
    };
    const float ceiling = kTop - 0.04f;
    lamp(LightKind::Wall, {-1.8f, ceiling - 0.1f, -14.0f}, {-kHalf, -0.05f, kNose}, {kHalf, kTop, kOpsFront}, 6.0f, down);
    lamp(LightKind::Wall, {1.8f, ceiling - 0.1f, -14.0f}, {-kHalf, -0.05f, kNose}, {kHalf, kTop, kOpsFront}, 6.0f, down);
    for (const float z : {-9.5f, -6.0f})
    {
        lamp(LightKind::Ceiling, {0.0f, ceiling, z}, {-kHalf, -0.05f, kOpsFront}, {kHalf, kTop, kCrewFront}, 8.0f);
    }
    lamp(LightKind::Ceiling, {0.0f, ceiling, 0.0f}, {-kCorridor, -0.05f, kCrewFront}, {kCorridor, kTop, kBayFront}, 7.0f);
    lamp(LightKind::Wall, {-2.1f, ceiling - 0.1f, -0.2f}, {-kHalf, -0.05f, kCrewFront}, {-kCorridor, kTop, kBayFront}, 6.0f, down);
    lamp(LightKind::Ceiling, {2.1f, ceiling, -0.5f}, {kCorridor, -0.05f, kCrewFront}, {kHalf, kTop, kBayFront}, 7.0f);
    for (const float x : {-3.2f, 3.2f})
    {
        for (const float z : {7.5f, 15.5f})
        {
            lamp(LightKind::Flood, {x, kBayTop - 0.1f, z}, {-kBayHalf, -0.05f, kBayFront}, {kBayHalf, kBayTop, kBayBack}, 14.0f, down);
            bayFloods.push_back(static_cast<int>(lights.Count()) - 1);
        }
    }
    lamp(LightKind::Ceiling, {0.0f, ceiling, 20.6f}, {-kHalf, -0.05f, kBayBack}, {kHalf, kTop, kStern}, 7.0f);
    lamp(LightKind::Wall, {0.0f, ceiling - 0.1f, 23.9f}, {-kHalf, -0.05f, kBayBack}, {kHalf, kTop, kStern}, 6.0f, down);
}

// --- The outside --------------------------------------------------------------------------------------------------

// A part of the hull model: a box between two corners.
ModelPart& HullBox(ModelAsset& model, const std::string& name, const glm::vec3& lo, const glm::vec3& hi, const glm::vec3& colour,
                   float roughness = 0.7f, float metallic = 0.0f, float emissive = 0.0f)
{
    ModelPart part;
    part.name = name;
    part.shape = PartShape::Box;
    part.position = (lo + hi) * 0.5f;
    part.size = glm::abs(hi - lo);
    part.color = colour;
    part.roughness = roughness;
    part.metallic = metallic;
    part.emissive = emissive;
    model.parts.push_back(part);
    return model.parts.back();
}

ModelPart& HullCylinder(ModelAsset& model, const std::string& name, const glm::vec3& centre, float diameter, float length, const glm::vec3& rotation,
                        const glm::vec3& colour, float metallic = 0.0f, float emissive = 0.0f)
{
    ModelPart& part = HullBox(model, name, centre - glm::vec3(diameter * 0.5f, length * 0.5f, diameter * 0.5f),
                              centre + glm::vec3(diameter * 0.5f, length * 0.5f, diameter * 0.5f), colour, 0.45f, metallic, emissive);
    part.shape = PartShape::Cylinder;
    part.rotation = rotation;
    return part;
}

// A quad facing out from a centre, and a block narrowing from one upright rectangle across x to another.
void OutwardQuad(MeshData& mesh, const glm::vec3& a, glm::vec3 b, const glm::vec3& c, glm::vec3 d, const glm::vec3& centre)
{
    glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
    if (glm::dot(normal, (a + b + c + d) * 0.25f - centre) < 0.0f)
    {
        std::swap(b, d);
        normal = -normal;
    }
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 corners[4] = {a, b, c, d};
    const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    for (int i = 0; i < 4; ++i)
    {
        mesh.vertices.push_back(MeshVertex{corners[i], normal, uvs[i]});
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

MeshData Tapered(float backZ, float backHalf, float backLow, float backHigh, float frontZ, float frontHalf, float frontLow, float frontHigh)
{
    const glm::vec3 b0{-backHalf, backLow, backZ}, b1{backHalf, backLow, backZ}, b2{backHalf, backHigh, backZ}, b3{-backHalf, backHigh, backZ};
    const glm::vec3 f0{-frontHalf, frontLow, frontZ}, f1{frontHalf, frontLow, frontZ}, f2{frontHalf, frontHigh, frontZ},
        f3{-frontHalf, frontHigh, frontZ};
    const glm::vec3 centre = (b0 + b1 + b2 + b3 + f0 + f1 + f2 + f3) / 8.0f;
    MeshData mesh;
    OutwardQuad(mesh, b0, b1, b2, b3, centre);
    OutwardQuad(mesh, f0, f1, f2, f3, centre);
    OutwardQuad(mesh, b0, b1, f1, f0, centre);
    OutwardQuad(mesh, b3, b2, f2, f3, centre);
    OutwardQuad(mesh, b0, b3, f3, f0, centre);
    OutwardQuad(mesh, b1, b2, f2, f1, centre);
    return mesh;
}

// A section of hull: an outline across the ship (x, y; convex, either way round) drawn along it from z0 to z1, its sides
// only. Open, the outline's last point is not joined back to its first (the bay, open underneath). Its ends are Caps.
MeshData Extruded(const std::vector<glm::vec2>& outline, float z0, float z1, bool closed)
{
    MeshData mesh;
    glm::vec2 centre{0.0f};
    for (const glm::vec2& point : outline)
    {
        centre += point;
    }
    centre /= static_cast<float>(std::max<size_t>(outline.size(), 1));
    const glm::vec3 middle{centre, (z0 + z1) * 0.5f};
    const size_t edges = closed ? outline.size() : outline.size() - 1;
    for (size_t i = 0; i < edges; ++i)
    {
        const glm::vec2 a = outline[i];
        const glm::vec2 b = outline[(i + 1) % outline.size()];
        OutwardQuad(mesh, {a, z0}, {b, z0}, {b, z1}, {a, z1}, middle);
    }
    return mesh;
}

// How far along a ray from inside a convex outline it meets the outline.
float RayToOutline(const std::vector<glm::vec2>& outline, const glm::vec2& from, const glm::vec2& way)
{
    float nearest = 1.0e9f;
    for (size_t i = 0; i < outline.size(); ++i)
    {
        const glm::vec2 a = outline[i];
        const glm::vec2 edge = outline[(i + 1) % outline.size()] - a;
        const float across = way.x * edge.y - way.y * edge.x;
        if (std::abs(across) < 1.0e-9f)
        {
            continue;
        }
        const glm::vec2 to = a - from;
        const float t = (to.x * edge.y - to.y * edge.x) / across;
        const float u = (to.x * way.y - to.y * way.x) / across;
        if (t > 0.0f && u >= -1.0e-4f && u <= 1.0001f)
        {
            nearest = std::min(nearest, t);
        }
    }
    return nearest < 1.0e8f ? nearest : 0.0f;
}

// The end of a section at z, facing along +z or -z: the whole outline, or only the ring of it outside the hole (another
// convex outline inside it -- the section joined on there), so the end never covers the way through into the next.
// Laid out by rays from the hole's middle, at every corner of either and evenly between, so both edges are followed.
MeshData Cap(const std::vector<glm::vec2>& outline, const std::vector<glm::vec2>& hole, float z, bool facingForward)
{
    MeshData mesh;
    const std::vector<glm::vec2>& middleOf = hole.empty() ? outline : hole;
    glm::vec2 centre{0.0f};
    for (const glm::vec2& point : middleOf)
    {
        centre += point;
    }
    centre /= static_cast<float>(std::max<size_t>(middleOf.size(), 1));
    std::vector<float> angles;
    for (int i = 0; i < 96; ++i)
    {
        angles.push_back(static_cast<float>(i) / 96.0f * glm::two_pi<float>());
    }
    for (const std::vector<glm::vec2>* shape : {&outline, &hole})
    {
        for (const glm::vec2& point : *shape)
        {
            float angle = std::atan2(point.y - centre.y, point.x - centre.x);
            angles.push_back(angle < 0.0f ? angle + glm::two_pi<float>() : angle);
        }
    }
    std::sort(angles.begin(), angles.end());
    const glm::vec3 normal{0.0f, 0.0f, facingForward ? 1.0f : -1.0f};
    std::vector<glm::vec3> outer;
    std::vector<glm::vec3> inner;
    for (const float angle : angles)
    {
        const glm::vec2 way{std::cos(angle), std::sin(angle)};
        const float far = RayToOutline(outline, centre, way);
        const float near = hole.empty() ? 0.0f : std::min(RayToOutline(hole, centre, way), far);
        outer.push_back({centre + way * far, z});
        inner.push_back({centre + way * near, z});
    }
    for (size_t i = 0; i < angles.size(); ++i)
    {
        const size_t j = (i + 1) % angles.size();
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec3& point : {inner[i], outer[i], outer[j], inner[j]})
        {
            mesh.vertices.push_back(MeshVertex{point, normal, {0.0f, 0.0f}});
        }
        // Wound to face the way the end faces.
        const bool forward = glm::dot(glm::cross(outer[i] - inner[i], outer[j] - inner[i]), normal) >= 0.0f;
        if (forward)
        {
            mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        else
        {
            mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
        }
    }
    return mesh;
}

void HullMesh(ModelAsset& model, const std::string& name, MeshData mesh, const glm::vec3& colour)
{
    ModelPart part;
    part.name = name;
    part.shape = PartShape::Mesh;
    part.size = glm::vec3(1.0f);
    part.mesh = std::move(mesh);
    part.color = colour;
    part.roughness = 0.7f;
    model.parts.push_back(part);
}

} // namespace

namespace
{

// The hull's outside: the plating painted in the campaign's colours and worn -- chipped and scratched through to the metal,
// more in some places than others, grime gathered in patches (Material::surfaceWear) -- the engines, frames and masts painted
// dark and less worn; the trim (stripes, door frames) clean paint.
void BareMetal(ModelAsset& model)
{
    static const char* const kPlating[] = {"skin", "body", "body_front", "chin", "brow", "bay", "bay_front", "bay_back", "bay_roof_plate", "roof_plate",
                                           "plate", "bay_panel", "spine", "bay_belly"};
    static const char* const kDark[] = {"engine", "engine_band", "engine_room", "engine_room_back", "nozzle", "pylon", "mast", "array",
                                        "array_boom", "dish", "dish_mount", "bay_rib"};
    // Painted trim: the campaign's colours, kept clean.
    static const char* const kTrim[] = {"door_frame", "door_lining", "belt", "visor"};
    for (ModelPart& part : model.parts)
    {
        const size_t cut = part.name.find_last_of('_');
        const bool numbered = cut != std::string::npos && cut + 1 < part.name.size() &&
                              part.name.find_first_not_of("0123456789", cut + 1) == std::string::npos;
        const std::string stem = numbered ? part.name.substr(0, cut) : part.name;
        const auto is = [&](const char* const* list, size_t count) { return std::find(list, list + count, stem) != list + count; };
        // Rough enough everywhere that the sun glancing off a flat panel is a soft sheen across it, not a blinding mirror.
        if (is(kPlating, std::size(kPlating)))
        {
            part.surface = "painted_metal";
            part.surfaceScale = 2.2f;
            part.surfaceOnThing = true;
            part.surfaceWear = 0.55f;
            part.metallic = 0.45f;
            part.roughness = 0.6f;
        }
        else if (is(kTrim, std::size(kTrim)))
        {
            part.metallic = 0.6f;
            part.roughness = 0.48f;
        }
        else if (is(kDark, std::size(kDark)))
        {
            part.surface = "painted_metal";
            part.surfaceScale = 1.6f;
            part.surfaceOnThing = true;
            part.surfaceWear = 0.4f;
            part.metallic = 0.7f;
            part.roughness = 0.62f;
        }
    }
}

// A fitting (a leg, the stair, a flap) painted and worn like the hull: all of it but its rubber (the roughest parts), its
// polished piston, its treads and its glow -- and the deck you walk on, which is chequer plate.
void Weathered(ModelAsset& model, float wear = 0.6f)
{
    for (ModelPart& part : model.parts)
    {
        if (part.name.find("deck") != std::string::npos)
        {
            part.surface = "deck_plate";
            part.surfaceScale = 1.0f;
            part.surfaceKeep = 0.5f;
            part.surfaceOnThing = true;
            continue;
        }
        if (part.roughness >= 0.9f || part.emissive > 0.0f || part.name.find("piston") != std::string::npos ||
            part.name.find("tread") != std::string::npos)
        {
            continue;
        }
        part.surface = "painted_metal";
        part.surfaceScale = 0.8f;
        part.surfaceOnThing = true;
        part.surfaceWear = wear;
        part.metallic = std::min(part.metallic, 0.55f);
        part.roughness = std::max(part.roughness, 0.5f);
    }
}

} // namespace

ModelAsset ShipMap::HullModel(const ShipHullLook& look, bool stage)
{
    // In the ship's frame, round its rooms: the skin a few centimetres outside every outer wall and roof, so it covers them
    // seen from outside and never shares a face with them; the windows' gaps through it where theirs are.
    ModelAsset model;
    model.name = "ship_hull";
    int count = 0;
    const auto name = [&](const char* stem) { return std::string(stem) + "_" + std::to_string(count++); };
    const glm::vec3 primary = look.primary;
    const glm::vec3 secondary = look.secondary;
    const glm::vec3 accent = look.accent;
    const glm::vec3 dark{0.12f, 0.12f, 0.13f};
    const glm::vec3 glass{0.95f, 0.78f, 0.5f};
    const float skin = 0.06f;
    const float outer = kHalf + kWallT;      // the crew sections' outer walls
    const float bayOuter = kBayHalf + kWallT;
    const float side = outer + skin;
    const float belly = -kSlab - 0.4f;
    const float top = kRoof + 0.06f;

    // --- The cockpit: its own section ahead of the body, narrower and lower, skin round its windows --------------------
    const float front = kNose - kWallT;
    for (const float s : {-1.0f, 1.0f})
    {
        const float x0 = s < 0.0f ? -side : outer;
        const float x1 = s < 0.0f ? -outer : side;
        HullBox(model, name("skin"), {x0, belly, front}, {x1, top, kSideWindow.from}, primary);
        HullBox(model, name("skin"), {x0, belly, kSideWindow.to}, {x1, top, kOpsFront}, primary);
        HullBox(model, name("skin"), {x0, belly, kSideWindow.from}, {x1, kSideWindow.bottom, kSideWindow.to}, primary);
        HullBox(model, name("skin"), {x0, kSideWindow.top, kSideWindow.from}, {x1, top, kSideWindow.to}, primary);
    }
    HullBox(model, name("skin"), {-outer, kRoof, front}, {outer, top, kOpsFront}, primary);
    HullBox(model, name("skin"), {-outer, belly, front}, {outer, -kSlab, kOpsFront}, primary);
    const float face = front - skin;
    HullBox(model, name("skin"), {-side, belly, face}, {-kWindscreen.to, top, front}, primary);
    HullBox(model, name("skin"), {kWindscreen.to, belly, face}, {side, top, front}, primary);
    HullBox(model, name("skin"), {-kWindscreen.to, belly, face}, {kWindscreen.to, kWindscreen.bottom, front}, primary);
    HullBox(model, name("skin"), {-kWindscreen.to, kWindscreen.top, face}, {kWindscreen.to, top, front}, primary);
    HullMesh(model, name("chin"), Tapered(face, side, belly, kWindscreen.bottom - 0.05f, face - 2.8f, 1.6f, -0.2f, 0.5f), secondary);
    HullMesh(model, name("brow"), Tapered(face, side, kWindscreen.top + 0.05f, top, face - 1.0f, 2.6f, kWindscreen.top + 0.15f, top - 0.35f), primary);
    HullBox(model, name("visor"), {-2.6f, kWindscreen.top + 0.02f, face - 0.55f}, {2.6f, kWindscreen.top + 0.12f, face - 0.05f}, dark, 0.5f, 0.8f);
    HullMesh(model, name("nose_stripe"), Tapered(face - 1.2f, 2.45f, -0.05f, 0.25f, face - 1.6f, 2.15f, -0.05f, 0.25f), accent);

    // --- The body: sections drawn along the spine from outlines across it, their long edges bevelled ----------------------
    // The crew sections from the ops room aft to the bay, wider and taller than the cockpit ahead of them; the bay, widest
    // and tallest, open underneath where its doors are; and the engine room aft of it. Each a little outside the rooms in it,
    // so nothing of the rooms shows through, even at the bevels.
    const float bodySide = outer + 0.25f;
    const float bodyTop = kRoof + 0.35f;
    const float bodyLow = belly - 0.1f;
    const float bayWide = bayOuter + 0.3f;
    const float bayHigh = kBayRoof + 0.25f;
    const float bayLow = belly - 0.05f;
    const auto bevelled = [](float half, float low, float high, float topCut, float bottomCut)
    {
        return std::vector<glm::vec2>{{-half, low + bottomCut}, {-half, high - topCut}, {-half + topCut, high}, {half - topCut, high},
                                      {half, high - topCut},     {half, low + bottomCut}, {half - bottomCut, low}, {-half + bottomCut, low}};
    };
    const float bayFront = kBayFront - kWallT - skin;
    const float bayBack = kBayBack + kWallT + skin;
    const float tail = kStern + kWallT + skin + 0.1f;
    const std::vector<glm::vec2> bodyOutline = bevelled(bodySide, bodyLow, bodyTop, 0.5f, 0.45f);
    const std::vector<glm::vec2> cockpitOutline{{-side, belly}, {-side, top}, {side, top}, {side, belly}};
    {
        // Ahead of the stair's slot and aft of it, all round; either side of the door, all round but the slot; through the
        // door's length, all round but its port side from the slot's foot to over the door, the sill between them a block of
        // its own. And the openings lined, the skin to the wall.
        const float doorFrom = KestrelStation::kAirlockFrom - 0.02f;
        const float doorTo = KestrelStation::kAirlockTo + 0.02f;
        HullMesh(model, name("body"), Extruded(bodyOutline, kOpsFront, kStairSlotFrom, true), primary);
        HullMesh(model, name("body"), Extruded(bodyOutline, kStairSlotTo, bayFront, true), primary);
        const auto open = [&](float from, float to)
        {
            std::vector<glm::vec2> around{{bodyOutline[0].x, from}};
            for (size_t i = 1; i < bodyOutline.size(); ++i)
            {
                around.push_back(bodyOutline[i]);
            }
            around.push_back(bodyOutline[0]);
            around.push_back({bodyOutline[0].x, to});
            return around;
        };
        HullMesh(model, name("body"), Extruded(open(kStairSlotTop, kStairSlotLow), kStairSlotFrom, doorFrom, false), primary);
        HullMesh(model, name("body"), Extruded(open(kStairSlotTop, kStairSlotLow), doorTo, kStairSlotTo, false), primary);
        HullMesh(model, name("body"), Extruded(open(kDoorTop + 0.1f, kStairSlotLow), doorFrom, doorTo, false), primary);
        const float skinX = bodyOutline[0].x;
        HullBox(model, name("door_sill"), {skinX, kStairSlotTop, doorFrom}, {-outer, -0.02f, doorTo}, dark, 0.6f, 0.6f);
        // The slot: dark inside, its roof and floor and ends, and at its back (in the floor, where nothing of the rooms is)
        // a wall the stair goes in through.
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotTop, kStairSlotFrom + 0.005f}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, doorFrom},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotTop, doorTo}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, kStairSlotTo - 0.005f},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotLow - 0.04f, kStairSlotFrom - 0.04f},
                {-kHalf + 0.1f, kStairSlotLow, kStairSlotTo + 0.04f}, dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotLow, kStairSlotFrom - 0.04f}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, kStairSlotFrom},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotLow, kStairSlotTo}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, kStairSlotTo + 0.04f},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_back"), {-kHalf + 0.1f, kStairSlotLow - 0.04f, kStairSlotFrom - 0.04f}, {-kHalf + 0.14f, kStairSlotTop + 0.03f, kStairSlotTo + 0.04f},
                {0.05f, 0.05f, 0.055f}, 0.9f, 0.0f);
        HullBox(model, name("door_lining"), {skinX, -0.02f, doorFrom}, {-outer, kDoorTop + 0.1f, doorFrom + 0.06f}, dark, 0.6f, 0.6f);
        HullBox(model, name("door_lining"), {skinX, -0.02f, doorTo - 0.06f}, {-outer, kDoorTop + 0.1f, doorTo}, dark, 0.6f, 0.6f);
        // Each piece a little inside the next, so no two share a face.
        HullBox(model, name("door_lining"), {skinX + 0.01f, kDoorTop, doorFrom + 0.06f}, {-outer - 0.01f, kDoorTop + 0.09f, doorTo - 0.06f}, dark, 0.6f, 0.6f);
        HullBox(model, name("door_frame"), {skinX - 0.06f, kStairSlotTop + 0.015f, doorFrom - 0.12f}, {skinX + 0.02f, kDoorTop + 0.22f, doorFrom}, accent, 0.6f);
        HullBox(model, name("door_frame"), {skinX - 0.06f, kStairSlotTop + 0.015f, doorTo}, {skinX + 0.02f, kDoorTop + 0.22f, doorTo + 0.12f}, accent, 0.6f);
        HullBox(model, name("door_frame"), {skinX - 0.065f, kDoorTop + 0.105f, doorFrom + 0.005f}, {skinX + 0.025f, kDoorTop + 0.235f, doorTo - 0.005f}, accent,
                0.6f);
    }
    // Its ends only where they show from outside: the step up from the cockpit ahead of it, round the cockpit -- never
    // across the door into it -- and nothing aft, where it goes into the bay.
    HullMesh(model, name("body_front"), Cap(bodyOutline, cockpitOutline, kOpsFront, false), primary);
    HullMesh(model, name("engine_room"), Extruded(bodyOutline, bayBack, tail, true), secondary);
    HullMesh(model, name("engine_room_back"), Cap(bodyOutline, {}, tail, true), secondary);
    const std::vector<glm::vec2> bayOutline{{-bayWide, bayLow},        {-bayWide, bayHigh - 0.4f}, {-bayWide + 0.4f, bayHigh},
                                            {bayWide - 0.4f, bayHigh}, {bayWide, bayHigh - 0.4f},  {bayWide, bayLow}};
    HullMesh(model, name("bay"), Extruded(bayOutline, bayFront, bayBack, false), secondary);
    // Its ends: the rings round the body forward and the engine room aft, which go on through them.
    HullMesh(model, name("bay_front"), Cap(bayOutline, bodyOutline, bayFront, false), secondary);
    HullMesh(model, name("bay_back"), Cap(bayOutline, bodyOutline, bayBack, true), secondary);
    // Its belly round the doors' shaft, just inside the bay's sides.
    const float inside = bayWide - 0.02f;
    HullBox(model, name("bay_belly"), {-inside, bayLow, bayFront}, {inside, -kSlab, kDoorsFront}, secondary, 0.6f, 0.4f);
    HullBox(model, name("bay_belly"), {-inside, bayLow, kDoorsBack}, {inside, -kSlab, bayBack}, secondary, 0.6f, 0.4f);
    HullBox(model, name("bay_belly"), {-inside, bayLow, kDoorsFront}, {-kDoorsHalfX - 0.05f, -kSlab, kDoorsBack}, secondary, 0.6f, 0.4f);
    HullBox(model, name("bay_belly"), {kDoorsHalfX + 0.05f, bayLow, kDoorsFront}, {inside, -kSlab, kDoorsBack}, secondary, 0.6f, 0.4f);

    // --- What is on the body: a belt of the accent, plates, lit portholes, the spine and plating on the roof -------------
    for (const float s : {-1.0f, 1.0f})
    {
        const float b0 = s < 0.0f ? -bodySide - 0.04f : bodySide;
        const float b1 = s < 0.0f ? -bodySide : bodySide + 0.04f;
        // To port, round the boarding door rather than across it.
        if (s < 0.0f)
        {
            HullBox(model, name("belt"), {b0, 0.15f, kOpsFront + 0.3f}, {b1, 0.55f, KestrelStation::kAirlockFrom - 0.2f}, accent);
            HullBox(model, name("belt"), {b0, 0.15f, KestrelStation::kAirlockTo + 0.2f}, {b1, 0.55f, bayFront - 0.3f}, accent);
        }
        else
        {
            HullBox(model, name("belt"), {b0, 0.15f, kOpsFront + 0.3f}, {b1, 0.55f, bayFront - 0.3f}, accent);
        }
        // To port, either side of the stair's slot.
        if (s < 0.0f)
        {
            HullBox(model, name("plate"), {b0, -0.45f, -10.5f}, {b1, -0.05f, kStairSlotFrom - 0.25f}, secondary, 0.6f, 0.4f);
            HullBox(model, name("plate"), {b0, -0.45f, kStairSlotTo + 0.25f}, {b1, -0.05f, -5.0f}, secondary, 0.6f, 0.4f);
        }
        else
        {
            HullBox(model, name("plate"), {b0, -0.45f, -10.5f}, {b1, -0.05f, -5.0f}, secondary, 0.6f, 0.4f);
        }
        HullBox(model, name("plate"), {b0, -0.45f, -3.5f}, {b1, -0.05f, 2.5f}, secondary, 0.6f, 0.4f);
        for (float z = -9.8f; z < 2.6f; z += 2.4f)
        {
            if (s < 0.0f && z + 0.5f > KestrelStation::kAirlockFrom - 0.2f && z < KestrelStation::kAirlockTo + 0.2f)
            {
                continue; // where the boarding door is
            }
            HullBox(model, name("fx_porthole"), {b0, 1.55f, z}, {b1, 1.9f, z + 0.5f}, glass, 0.4f, 0.0f, 1.3f);
        }
        // On the bay's sides: raised panels between ribs, and a stripe of the accent along it.
        // Each sunk a little way into the side, by a different amount, so no two share a face there.
        const float p0 = s < 0.0f ? -bayWide - 0.05f : bayWide - 0.01f;
        const float p1 = s < 0.0f ? -bayWide + 0.01f : bayWide + 0.05f;
        for (float z = kBayFront; z < kBayBack - 1.0f; z += 4.0f)
        {
            HullBox(model, name("bay_panel"), {p0, 0.4f, z + 0.4f}, {p1, 3.9f, z + 3.4f}, primary);
            HullBox(model, name("bay_rib"), {p0 - (s < 0.0f ? 0.04f : 0.02f), -0.6f, z + 3.6f}, {p1 + (s < 0.0f ? 0.02f : 0.04f), 5.6f, z + 3.85f}, dark,
                    0.5f, 0.8f);
        }
        HullBox(model, name("bay_stripe"), {p0 - (s < 0.0f ? 0.03f : 0.01f), 4.4f, bayFront + 0.3f}, {p1 + (s < 0.0f ? 0.01f : 0.03f), 4.9f, bayBack - 0.3f},
                accent);
    }
    HullBox(model, name("spine"), {-0.8f, bodyTop, -10.8f}, {0.8f, bodyTop + 0.35f, bayFront}, secondary, 0.6f, 0.4f);
    // On the body roof only: none runs on past where the bay rises from it (they stood out inside the bay).
    const float plateEnd = bayFront - 0.3f;
    for (float z = -10.5f; z < 2.0f; z += 4.0f)
    {
        HullBox(model, name("roof_plate"), {-3.2f, bodyTop, z}, {-1.2f, bodyTop + 0.06f, std::min(z + 3.0f, plateEnd)}, secondary, 0.6f, 0.4f);
        HullBox(model, name("roof_plate"), {1.2f, bodyTop, z + 0.5f}, {3.2f, bodyTop + 0.06f, std::min(z + 3.5f, plateEnd)}, secondary, 0.6f, 0.4f);
    }
    for (float z = bayFront + 1.0f; z < bayBack - 2.0f; z += 5.0f)
    {
        HullBox(model, name("bay_roof_plate"), {-4.6f, bayHigh, z}, {4.6f, bayHigh + 0.06f, z + 3.6f}, primary);
    }

    // --- Sensors on the roof: a mast; a dish with the first upgrade; arrays either side with the third ------------------
    HullBox(model, name("mast"), {-0.08f, bodyTop + 0.35f, -8.08f}, {0.08f, bodyTop + 2.2f, -7.92f}, dark, 0.5f, 0.8f);
    HullBox(model, name("fx_mast_light"), {-0.1f, bodyTop + 2.2f, -8.1f}, {0.1f, bodyTop + 2.35f, -7.9f}, {1.0f, 0.15f, 0.1f}, 0.4f, 0.0f, 4.0f);
    if (look.sensors >= 1)
    {
        HullBox(model, name("dish_mount"), {-0.25f, bayHigh + 0.06f, 9.6f}, {0.25f, bayHigh + 0.95f, 10.1f}, dark, 0.5f, 0.8f);
        HullCylinder(model, name("dish"), {0.0f, bayHigh + 1.45f, 9.85f}, 2.2f + 0.4f * static_cast<float>(std::min(look.sensors, 4)), 0.15f,
                     {55.0f, 0.0f, 0.0f}, secondary);
    }
    if (look.sensors >= 3)
    {
        for (const float s : {-1.0f, 1.0f})
        {
            HullBox(model, name("array_boom"), {s < 0.0f ? -bayWide - 2.6f : bayWide - 0.04f, 3.6f, 14.0f}, {s < 0.0f ? -bayWide + 0.04f : bayWide + 2.6f, 3.75f, 14.2f},
                    dark, 0.5f, 0.8f);
            HullBox(model, name("array"), {s < 0.0f ? -bayWide - 2.7f : bayWide + 2.4f, 2.4f, 13.4f},
                    {s < 0.0f ? -bayWide - 2.4f : bayWide + 2.7f, 5.0f, 14.8f}, secondary, 0.6f, 0.4f);
        }
    }

    // --- The engines aft: a main drive and, as the drive is upgraded, nacelles either side and larger nozzles ------------
    const float aft = tail;
    const float tier = static_cast<float>(std::clamp(look.drive, 0, 5));
    struct Engine
    {
        float x;
        float y;
        float half;
        float length;
    };
    std::vector<Engine> engines{{0.0f, 1.25f, 1.6f + 0.15f * tier, 3.0f + 0.4f * tier}};
    if (look.drive >= 2)
    {
        // Clear of the bay's side, a pylon's width out.
        const float half = 1.0f + 0.12f * tier;
        engines.push_back({-(bayWide + 0.6f + half), 2.5f, half, 6.0f + 0.5f * tier});
        engines.push_back({bayWide + 0.6f + half, 2.5f, half, 6.0f + 0.5f * tier});
    }
    else
    {
        engines.push_back({-2.55f, 0.9f, 0.6f, 2.2f});
        engines.push_back({2.55f, 0.9f, 0.6f, 2.2f});
    }
    int engineIndex = 0;
    for (const Engine& engine : engines)
    {
        const bool nacelle = std::abs(engine.x) > outer;
        // A nacelle is carried on a pylon from the bay's side, along it from the bay's after end.
        const float z0 = nacelle ? kBayBack - 3.0f : aft;
        const float z1 = z0 + engine.length;
        HullBox(model, name("engine"), {engine.x - engine.half, engine.y - engine.half, z0}, {engine.x + engine.half, engine.y + engine.half, z1},
                secondary, 0.6f, 0.4f);
        HullBox(model, name("engine_band"), {engine.x - engine.half - 0.05f, engine.y - engine.half - 0.05f, z0 + 0.6f},
                {engine.x + engine.half + 0.05f, engine.y + engine.half + 0.05f, z0 + 1.0f}, accent);
        if (nacelle)
        {
            const float inner = engine.x < 0.0f ? -bayWide + 0.05f : bayWide - 0.05f;
            const float out = engine.x < 0.0f ? engine.x + engine.half : engine.x - engine.half;
            HullBox(model, name("pylon"), {std::min(inner, out), engine.y - 0.2f, z0 + 1.2f}, {std::max(inner, out), engine.y + 0.2f, z0 + 3.2f}, dark,
                    0.5f, 0.8f);
        }
        HullCylinder(model, name("nozzle"), {engine.x, engine.y, z1 + 0.5f}, engine.half * 1.8f, 1.0f, {90.0f, 0.0f, 0.0f}, dark, 1.0f);
        // In the nozzle's mouth and proud of it, so no face of it lies close to one of the nozzle's. Dark until a burn lights it.
        HullCylinder(model, "fx_engine_glow_" + std::to_string(engineIndex++), {engine.x, engine.y, z1 + 1.05f}, engine.half * 1.5f, 0.3f,
                     {90.0f, 0.0f, 0.0f}, {0.55f, 0.75f, 1.0f});
    }

    // (Its landing gear and boarding stair are pieces of their own, that fold and slide: GearLegModel, StairLandingModel.)

    // Its lights: red to port, green to starboard, white at the tail.
    HullBox(model, "fx_nav_port", {-bayWide - 0.2f, 3.0f, kBayFront + 0.2f}, {-bayWide, 3.2f, kBayFront + 0.4f}, {1.0f, 0.1f, 0.08f}, 0.4f, 0.0f, 4.0f);
    HullBox(model, "fx_nav_starboard", {bayWide, 3.0f, kBayFront + 0.2f}, {bayWide + 0.2f, 3.2f, kBayFront + 0.4f}, {0.1f, 1.0f, 0.2f}, 0.4f, 0.0f,
            4.0f);
    HullBox(model, "fx_nav_tail", {-0.1f, bayHigh, kBayBack - 0.4f}, {0.1f, bayHigh + 0.2f, kBayBack - 0.2f}, {1.0f, 1.0f, 1.0f}, 0.4f, 0.0f, 4.0f);

    if (stage)
    {
        // What the rooms are on the stage: a dark core just inside the walls -- the cockpit and crew sections, the bay, the
        // engine room, each meeting the next back to back -- so the bay doors' shaft and every other gap shows a dark inside.
        const glm::vec3 coreColour{0.05f, 0.05f, 0.06f};
        const float coreBay = bayFront - 0.02f;
        const float coreAft = bayBack + 0.02f;
        HullBox(model, name("core"), {-outer + 0.05f, -kSlab + 0.05f, front + 0.05f}, {outer - 0.05f, kRoof - 0.05f, coreBay}, coreColour, 0.9f);
        HullBox(model, name("core"), {-bayOuter + 0.05f, -kSlab + 0.05f, coreBay}, {bayOuter - 0.05f, kBayRoof - 0.05f, coreAft}, coreColour, 0.9f);
        HullBox(model, name("core"), {-outer + 0.05f, -kSlab + 0.05f, coreAft}, {outer - 0.05f, kRoof - 0.05f, tail - 0.1f}, coreColour, 0.9f);
        // The cockpit's glass, lit from within; the boarding door shut.
        const glm::vec3 lit{0.55f, 0.45f, 0.3f};
        HullBox(model, name("fx_glass"), {kWindscreen.from, kWindscreen.bottom, front + 0.01f}, {kWindscreen.to, kWindscreen.top, front + 0.04f}, lit, 0.2f, 0.0f,
                0.6f);
        for (const float s : {-1.0f, 1.0f})
        {
            const float x0 = s < 0.0f ? -outer - 0.04f : outer + 0.02f;
            HullBox(model, name("fx_glass"), {x0, kSideWindow.bottom, kSideWindow.from}, {x0 + 0.02f, kSideWindow.top, kSideWindow.to}, lit, 0.2f, 0.0f, 0.6f);
        }
        for (const ModelPart& part : AirlockModel().parts)
        {
            model.parts.push_back(part);
            model.parts.back().name = name(part.name.c_str());
        }
    }
    BareMetal(model);
    GearHousings(model);
    return model;
}

namespace
{

// Kestrel, or the outpost planned from its seed: what is solid, what is only looked at, and its lamps.
void FieldModels(const FieldLook& look, ModelAsset& solid, ModelAsset& dressing, std::vector<KestrelStation::Lamp>& lamps,
                 std::vector<glm::vec3>* beacons = nullptr)
{
    if (look.kestrel)
    {
        solid = KestrelStation::Solid();
        dressing = KestrelStation::Dressing();
        lamps = KestrelStation::Lamps();
        return;
    }
    Outpost::Layout layout = Outpost::Generate(look.seed, look.ground, look.rock, look.style);
    solid = std::move(layout.solid);
    dressing = std::move(layout.dressing);
    lamps = std::move(layout.lamps);
    if (beacons != nullptr)
    {
        *beacons = std::move(layout.beacons);
    }
}

// Each of the outpost's lamps from one kept ready (Build); the rest put out of the way, on a circuit never lit.
void AimFieldLamps(LevelLights* lights, const std::vector<int>& pool, const glm::vec3& origin, const std::vector<KestrelStation::Lamp>& lamps, int circuit)
{
    if (lights == nullptr)
    {
        return;
    }
    for (size_t i = 0; i < pool.size(); ++i)
    {
        if (i < lamps.size())
        {
            const KestrelStation::Lamp& lamp = lamps[i];
            lights->Retune(pool[i], origin + lamp.at, lamp.direction, lamp.colour, lamp.intensity, lamp.range, lamp.inner, lamp.outer, circuit);
        }
        else
        {
            lights->Retune(pool[i], origin, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, kSpareFieldCircuit);
        }
    }
}

} // namespace

void ShipMap::SetField(Scene& scene, MeshLibrary& meshes, bool shown, const FieldLook& look)
{
    if (!m_built)
    {
        return;
    }
    // Its lamps lit while it is there (made once, with the ship: Build).
    if (m_lights != nullptr && m_lights->Powered(kFieldCircuit) != shown)
    {
        m_lights->SetPowered(kFieldCircuit, shown);
    }
    // Made again only for another outpost or another world's colours: the outpost solid underfoot, its dressing only to be
    // seen, its lamps where its lamps are.
    if (shown && (!m_field.Built() || !(look == m_fieldLook)))
    {
        m_fieldLook = look;
        m_field.Clear(scene, m_physics);
        m_fieldDressing.Clear(scene, nullptr);
        ModelAsset solid;
        ModelAsset dressing;
        std::vector<KestrelStation::Lamp> lamps;
        std::vector<glm::vec3> beacons;
        FieldModels(look, solid, dressing, lamps, &beacons);
        // A light in each beacon: one small red thing to draw each, shown when it flashes (UpdateFittings).
        ClearBeacons(scene);
        if (!beacons.empty())
        {
            const MeshHandle mesh = meshes.Upload(Primitives::Box({0.3f, 0.26f, 0.3f}), "outpost_beacon_light");
            Material red = Material::Diffuse({1.0f, 0.12f, 0.08f}, 0.3f);
            red.emissive = {6.0f, 0.5f, 0.3f};
            for (const glm::vec3& at : beacons)
            {
                const Entity light = scene.CreateMeshEntity("outpost_beacon", Transform{ToWorld(at)}, mesh, red);
                if (MeshRenderer* renderer = scene.GetMeshRenderer(light))
                {
                    renderer->castsShadow = false;
                    renderer->visible = false;
                    renderer->farVisible = true;
                }
                m_fieldBeacons.push_back(light);
            }
        }
        // Drawn merged: an outpost is hundreds of parts, and seen part by part it was thousands of things to draw.
        m_field.SetMerged(true);
        m_fieldDressing.SetMerged(true);
        m_field.Build(scene, meshes, m_physics, std::make_shared<ModelAsset>(std::move(solid)), Pose(glm::vec3(0.0f)), m_fieldGroup, "outpost_");
        m_fieldDressing.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(dressing)), Pose(glm::vec3(0.0f)), 0, "outpost_dressing_");
        FarVisible(scene, m_field);
        FarVisible(scene, m_fieldDressing);
        AimFieldLamps(m_lights, m_fieldLamps, kOrigin, lamps, kFieldCircuit);
    }
    // Taken off: nothing of it left to stand on.
    if (!shown && m_field.Built())
    {
        m_field.Clear(scene, m_physics);
        m_fieldDressing.Clear(scene, nullptr);
        ClearBeacons(scene);
    }
    m_fieldShown = shown;
    if (m_field.Built())
    {
        m_field.SetHidden(scene, !shown || (m_showingStage && !m_stageAtShip));
        m_fieldDressing.SetHidden(scene, !shown || (m_showingStage && !m_stageAtShip));
    }
}

void ShipMap::SetStageAtShip(bool atShip)
{
    if (atShip != m_stageAtShip)
    {
        m_stageAtShip = atShip;
        // (Which ship is shown is looked at again: ShowFor.)
        m_showSet = false;
    }
}

void ShipMap::ClearBeacons(Scene& scene)
{
    for (const Entity light : m_fieldBeacons)
    {
        scene.Destroy(light);
    }
    m_fieldBeacons.clear();
}

void ShipMap::FarVisible(Scene& scene, VehicleProp& prop)
{
    prop.SetFarVisible(scene);
}

ModelAsset ShipMap::AirlockModel()
{
    // The boarding door's hatch: a heavy panel inside the wall's thickness (never on either face of it, so it never shares
    // one), with a band of hazard paint across it, that slides aft into the wall to open.
    ModelAsset model;
    model.name = "airlock";
    const float x0 = -kHalf - kWallT + 0.03f;
    const float x1 = -kHalf - 0.03f;
    HullBox(model, "airlock_hatch", {x0, 0.0f, KestrelStation::kAirlockFrom}, {x1, kDoorTop, KestrelStation::kAirlockTo}, {0.24f, 0.25f, 0.26f}, 0.6f, 0.6f);
    HullBox(model, "airlock_stripe", {x1, 1.0f, KestrelStation::kAirlockFrom + 0.1f}, {x1 + 0.01f, 1.12f, KestrelStation::kAirlockTo - 0.1f},
            {0.8f, 0.6f, 0.12f}, 0.6f);
    HullBox(model, "airlock_stripe_out", {x0 - 0.01f, 1.0f, KestrelStation::kAirlockFrom + 0.1f}, {x0, 1.12f, KestrelStation::kAirlockTo - 0.1f},
            {0.8f, 0.6f, 0.12f}, 0.6f);
    return model;
}

ModelAsset ShipMap::AirlockInnerModel()
{
    // The airlock's inner door: a slab inside its wall's thickness (on neither face), a little bigger than the doorway so its edges
    // are in the wall, hazard paint across both faces; it slides aft into the wall to open.
    ModelAsset model;
    model.name = "airlock_inner";
    const float x0 = kLockWall - kLockWallT * 0.5f + 0.04f;
    const float x1 = kLockWall + kLockWallT * 0.5f - 0.04f;
    HullBox(model, "airlock_inner", {x0, 0.0f, kInnerFrom - 0.04f}, {x1, kDoorTop + 0.04f, kInnerTo}, {0.24f, 0.25f, 0.26f}, 0.6f, 0.6f);
    HullBox(model, "airlock_inner_stripe", {x1, 1.0f, kInnerFrom + 0.08f}, {x1 + 0.01f, 1.12f, kInnerTo - 0.08f}, {0.8f, 0.6f, 0.12f}, 0.6f);
    HullBox(model, "airlock_inner_stripe", {x0 - 0.01f, 1.0f, kInnerFrom + 0.08f}, {x0, 1.12f, kInnerTo - 0.08f}, {0.8f, 0.6f, 0.12f}, 0.6f);
    return model;
}

bool ShipMap::InInnerDoorway(const glm::vec3& point)
{
    const glm::vec3 local = point - kOrigin;
    return local.y > -0.6f && local.y < kDoorTop && std::abs(local.x - kLockWall) < kLockWallT * 0.5f + 0.45f && local.z > kInnerFrom - 0.3f &&
           local.z < kInnerTo + 0.3f;
}

void ShipMap::SetAirlockOpen(Scene& scene, MeshLibrary& meshes, bool open)
{
    (void)meshes;
    (void)scene;
    m_airlockOpen = open;
}

void ShipMap::UpdateAirlock(Scene& scene, MeshLibrary& meshes, float dt, bool blocked, bool innerBlocked)
{
    if (!m_built)
    {
        return;
    }
    // The inner door first: open while the outer is not wanted open and is all the way shut; shutting, it goes back open for anybody
    // in its way, and the outer waits for it.
    {
        const float before = m_innerSlide;
        const bool opening = (!m_airlockOpen && m_airlockSlide <= 0.0f) || (innerBlocked && m_innerSlide > 0.0f);
        m_innerSlide = std::clamp(m_innerSlide + (opening ? dt : -dt) / 0.8f, 0.0f, 1.0f);
        const bool solid = m_innerSlide <= 0.0f;
        bool rebuilt = false;
        if (!m_airlockInner.Built() || solid != m_innerSolid)
        {
            rebuilt = true;
            m_airlockInner.Clear(scene, m_physics);
            m_airlockInner.Build(scene, meshes, solid ? m_physics : nullptr, std::make_shared<ModelAsset>(AirlockInnerModel()), Pose(glm::vec3(0.0f)),
                                 m_group, "ship_airlock_inner_");
            m_innerSolid = solid;
            m_airlockInner.SetHidden(scene, m_showingStage);
        }
        if (rebuilt || before != m_innerSlide)
        {
            const float eased = m_innerSlide * m_innerSlide * (3.0f - 2.0f * m_innerSlide);
            m_airlockInner.Show(scene, Pose({0.0f, 0.0f, eased * kInnerSlide}, 0.0f));
        }
    }
    // The outer: sliding to where it is asked to be, over most of a second, only once the inner is all the way shut; solid only when
    // it is all the way shut. Not shutting on anybody: until it is all the way shut, somebody in the doorway sends it back open.
    const float before = m_airlockSlide;
    const bool opening = (m_airlockOpen && m_innerSlide <= 0.0f) || (blocked && m_airlockSlide > 0.0f);
    m_airlockSlide = std::clamp(m_airlockSlide + (opening ? dt : -dt) / 0.8f, 0.0f, 1.0f);
    const bool solid = m_airlockSlide <= 0.0f;
    if (!m_airlock.Built() || solid != m_airlockSolid)
    {
        m_airlock.Clear(scene, m_physics);
        m_airlock.Build(scene, meshes, solid ? m_physics : nullptr, std::make_shared<ModelAsset>(AirlockModel()), Pose(glm::vec3(0.0f)), m_group,
                        "ship_airlock_");
        m_airlockSolid = solid;
        m_airlock.SetHidden(scene, m_showingStage);
    }
    else if (before == m_airlockSlide)
    {
        return;
    }
    // Eased, as a heavy thing on runners moves.
    const float eased = m_airlockSlide * m_airlockSlide * (3.0f - 2.0f * m_airlockSlide);
    m_airlock.Show(scene, Pose({0.0f, 0.0f, eased * (KestrelStation::kAirlockTo - KestrelStation::kAirlockFrom + 0.05f)}, 0.0f));
}

namespace
{
// A pressure door's bulkhead (0 forward, 1 aft): its two faces along z.
void PressureDoorFaces(int which, float& z0, float& z1)
{
    z0 = which == 0 ? kBayFront - kWallT : kBayBack;
    z1 = z0 + kWallT;
}
constexpr float kPressureDoorSlide = 2.0f * kDoorHalf + 0.05f;
constexpr float kPressureDoorSeconds = 1.6f; // heavy: slower than the hatch
constexpr float kBayRefillSeconds = 5.0f;    // filling again by itself, with no cinematic to say how long
} // namespace

ModelAsset ShipMap::PressureDoorModel(int which)
{
    // A slab inside the bulkhead's thickness (on neither face of it, so it never shares one), a little bigger than the doorway so
    // its edges are in the wall, with hazard paint across both faces at waist height and a heavy bar along its leading edge.
    float z0 = 0.0f;
    float z1 = 0.0f;
    PressureDoorFaces(which, z0, z1);
    ModelAsset model;
    model.name = "pressure_door";
    const float in0 = z0 + 0.04f;
    const float in1 = z1 - 0.04f;
    HullBox(model, "pressure_door", {-kDoorHalf - 0.04f, 0.0f, in0}, {kDoorHalf, kDoorTop + 0.04f, in1}, {0.22f, 0.23f, 0.24f}, 0.55f, 0.6f);
    // (A hair proud of the slab every way, so no face of it lies in one of the slab's.)
    HullBox(model, "pressure_door_edge", {kDoorHalf - 0.09f, 0.005f, in0 - 0.005f}, {kDoorHalf + 0.005f, kDoorTop + 0.045f, in1 + 0.005f},
            {0.15f, 0.15f, 0.16f}, 0.5f, 0.7f);
    // The hazard band: yellow and black blocks, the same on both faces.
    const int blocks = 7;
    const float from = -kDoorHalf + 0.06f;
    const float to = kDoorHalf - 0.12f;
    for (int i = 0; i < blocks; ++i)
    {
        const float x0 = from + (to - from) * static_cast<float>(i) / blocks;
        const float x1 = from + (to - from) * static_cast<float>(i + 1) / blocks;
        const glm::vec3 paint = i % 2 == 0 ? glm::vec3(0.85f, 0.62f, 0.1f) : glm::vec3(0.04f, 0.04f, 0.04f);
        HullBox(model, "pressure_door_band", {x0, 0.95f, in0 - 0.01f}, {x1, 1.2f, in0}, paint, 0.6f);
        HullBox(model, "pressure_door_band", {x0, 0.95f, in1}, {x1, 1.2f, in1 + 0.01f}, paint, 0.6f);
    }
    return model;
}

void ShipMap::SealBay()
{
    m_baySealed = true;
    m_bayRate = 0.0f;
}

void ShipMap::PumpBay(bool out, float seconds)
{
    m_baySealed = true;
    m_bayTarget = out ? 0.0f : 1.0f;
    m_bayRate = 1.0f / std::max(seconds, 0.1f);
}

void ShipMap::EmptyBay()
{
    m_baySealed = true;
    m_bayPressure = 0.0f;
    m_bayTarget = 0.0f;
    m_bayRate = 0.0f;
    for (PressureDoor& door : m_pressureDoors)
    {
        door.slide = std::min(door.slide, 1.0e-3f); // shut at once (made solid by UpdateBay)
    }
}

bool ShipMap::InBayDoorway(const glm::vec3& point)
{
    const glm::vec3 local = point - kOrigin;
    if (local.y < -0.6f || local.y > kDoorTop || std::abs(local.x) > kDoorHalf + 0.35f)
    {
        return false;
    }
    for (int which = 0; which < 2; ++which)
    {
        float z0 = 0.0f;
        float z1 = 0.0f;
        PressureDoorFaces(which, z0, z1);
        if (local.z > z0 - 0.45f && local.z < z1 + 0.45f)
        {
            return true;
        }
    }
    return false;
}

void ShipMap::UpdateBay(Scene& scene, MeshLibrary& meshes, float dt, bool blocked, bool settle)
{
    if (!m_built)
    {
        return;
    }
    // Left sealed with nothing to finish it -- a cinematic stopped partway -- it fills again: nobody is shut out of the bay.
    if (settle && m_baySealed && m_bayRate <= 0.0f)
    {
        PumpBay(false, kBayRefillSeconds);
    }
    // The pumps: out only while both doors are shut (the interlock), back in whenever asked.
    if (m_bayRate > 0.0f && (m_bayTarget > m_bayPressure || BayDoorsShut()))
    {
        const float step = m_bayRate * dt;
        m_bayPressure = m_bayTarget > m_bayPressure ? std::min(m_bayPressure + step, m_bayTarget) : std::max(m_bayPressure - step, m_bayTarget);
        if (m_bayPressure == m_bayTarget)
        {
            m_bayRate = 0.0f;
            // Full again: the doors unlock.
            if (m_bayPressure >= 1.0f)
            {
                m_baySealed = false;
            }
        }
    }

    for (int which = 0; which < 2; ++which)
    {
        PressureDoor& door = m_pressureDoors[which];
        // Open while the bay has air and is not sealed; shutting, it goes back open for anybody in its way rather than shut on them
        // -- unless the bay has no air, where it is locked shut whatever is in the way.
        const float before = door.slide;
        const bool opening = (!m_baySealed && m_bayPressure >= 1.0f) || (blocked && door.slide > 0.0f && m_bayPressure >= 1.0f);
        door.slide = std::clamp(door.slide + (opening ? dt : -dt) / kPressureDoorSeconds, 0.0f, 1.0f);
        const bool solid = door.slide <= 0.0f;
        if (!door.prop.Built() || solid != door.solid)
        {
            door.prop.Clear(scene, m_physics);
            door.prop.Build(scene, meshes, solid ? m_physics : nullptr, std::make_shared<ModelAsset>(PressureDoorModel(which)), Pose(glm::vec3(0.0f)),
                            m_group, which == 0 ? "ship_pressure_fore_" : "ship_pressure_aft_");
            door.solid = solid;
            door.prop.SetHidden(scene, m_showingStage);
        }
        else if (before == door.slide)
        {
            continue;
        }
        const float eased = door.slide * door.slide * (3.0f - 2.0f * door.slide);
        door.prop.Show(scene, Pose({-eased * kPressureDoorSlide, 0.0f, 0.0f}, 0.0f));
    }

    // The beacons turn while the bay is sealed: a sweep about once a second, as a rotating lamp's beam goes past.
    const bool warning = m_baySealed;
    m_bayBeaconClock = warning ? m_bayBeaconClock + dt : 0.0f;
    const float sweep = 0.15f + 0.85f * std::pow(0.5f + 0.5f * std::cos(m_bayBeaconClock * glm::two_pi<float>() * 1.1f), 2.0f);
    for (const Entity beacon : m_bayBeacons)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(beacon))
        {
            renderer->visible = !m_showingStage;
            renderer->material.emissive = warning ? glm::vec3(6.0f, 2.6f, 0.3f) * (0.25f + 0.75f * sweep) : glm::vec3(0.25f, 0.12f, 0.02f);
        }
    }
    if (m_lights != nullptr)
    {
        for (const int lamp : m_bayWarnLamps)
        {
            m_lights->SetIntensity(lamp, warning ? 16.0f * sweep : 0.0f);
        }
    }
}

void ShipMap::Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights)
{
    if (m_built)
    {
        return;
    }
    const uint32_t group = physics.NewOverlapGroup();
    m_physics = &physics;
    m_lights = lights;
    m_group = group;
    m_fieldGroup = physics.NewOverlapGroup();
    {
        MapBuilder map(scene, meshes, &physics, "ship_");
        map.BeginBatching();
        map.Track(&m_entities, &m_bodies);
        map.SetStructure(group);
        Builder b(map, physics, group, m_bodies);
        BuildStructure(b);
        BuildRooms(b);
    }
    // Its outside, drawn round the rooms and never solid -- nobody is out there -- and the same again out on the stage.
    const auto hull = std::make_shared<ModelAsset>(HullModel(m_look));
    m_hull.Build(scene, meshes, nullptr, hull, Pose(glm::vec3(0.0f)), 0, "ship_hull_");
    m_stageHull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(HullModel(m_look, true)), {kStage, {1.0f, 0.0f, 0.0f, 0.0f}}, 0,
                      "ship_stage_");
    // Its landing gear and boarding stair, round the rooms and on the stage: put away until it stands on the ground.
    for (int which = 0; which < 2; ++which)
    {
        const std::string prefix = which == 0 ? "ship_" : "ship_stage_";
        for (int leg = 0; leg < 4; ++leg)
        {
            const std::string name = prefix + "leg" + std::to_string(leg) + "_";
            m_struts[which][leg].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(GearStrutModel()), Pose(GearHinge(leg)), 0, name + "strut_");
            m_pistons[which][leg].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(GearPistonModel()), Pose(GearHinge(leg)), 0, name + "piston_");
            m_feet[which][leg].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(GearFootModel()), Pose(GearHinge(leg)), 0, name + "foot_");
            FarVisible(scene, m_struts[which][leg]);
            FarVisible(scene, m_pistons[which][leg]);
            FarVisible(scene, m_feet[which][leg]);
            for (int side = 0; side < 2; ++side)
            {
                m_podDoors[which][leg][side].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(PodDoorModel(side)), Pose(GearHinge(leg)), 0,
                                                   name + "door" + std::to_string(side) + "_");
                FarVisible(scene, m_podDoors[which][leg][side]);
            }
        }
        m_stairLanding[which].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairLandingModel()), Pose(glm::vec3(0.0f)), 0,
                                    prefix + "stair_landing_");
        m_stairRamp[which].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairRampModel()), Pose(glm::vec3(0.0f)), 0,
                                 prefix + "stair_ramp_");
        FarVisible(scene, m_stairLanding[which]);
        FarVisible(scene, m_stairRamp[which]);
        m_stairFlap[which].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairFlapModel(m_look.primary)), Pose(glm::vec3(0.0f)), 0,
                                 prefix + "stair_flap_");
        FarVisible(scene, m_stairFlap[which]);
        for (int side = 0; side < 2; ++side)
        {
            m_stairRails[which][side].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairRailModel(side)), Pose(glm::vec3(0.0f)), 0,
                                            prefix + "stair_rail" + std::to_string(side) + "_");
            m_stairPosts[which][side].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairPostModel(side)), Pose(glm::vec3(0.0f)), 0,
                                            prefix + "stair_post" + std::to_string(side) + "_");
            FarVisible(scene, m_stairRails[which][side]);
            FarVisible(scene, m_stairPosts[which][side]);
        }
    }
    m_fittingsSet = false;
    // The bay's warning beacons' lenses, over each pressure door on both sides of it, so the warning is seen from outside the bay too.
    {
        const MeshHandle lens = meshes.Upload(Primitives::Box({0.22f, 0.14f, 0.1f}), "ship_bay_beacon");
        Material amber = Material::Diffuse({1.0f, 0.6f, 0.15f}, 0.3f);
        amber.emissive = {0.25f, 0.12f, 0.02f};
        for (int which = 0; which < 2; ++which)
        {
            float z0 = 0.0f;
            float z1 = 0.0f;
            PressureDoorFaces(which, z0, z1);
            for (const float z : {z0 - 0.05f, z1 + 0.05f})
            {
                const Entity beacon = scene.CreateMeshEntity("ship_bay_beacon", Transform{ToWorld({0.0f, kDoorTop + 0.2f, z})}, lens, amber);
                if (MeshRenderer* renderer = scene.GetMeshRenderer(beacon))
                {
                    renderer->castsShadow = false;
                }
                m_bayBeacons.push_back(beacon);
            }
        }
    }
    if (lights != nullptr)
    {
        BuildLamps(scene, meshes, *lights, m_bayFloods);
        m_bayLitOpen = false;
        // The bay's warning beacons, one over each pressure door, shining into the bay: dark until it is sealed.
        for (int which = 0; which < 2; ++which)
        {
            const float into = which == 0 ? 1.0f : -1.0f;
            const float z = which == 0 ? kBayFront + 0.2f : kBayBack - 0.2f;
            m_bayWarnLamps[which] = lights->AddLamp(kOrigin + glm::vec3(0.0f, kDoorTop + 0.45f, z), {0.0f, -0.45f, into}, {1.0f, 0.55f, 0.12f}, 0.0f,
                                                    14.0f, 70.0f, 120.0f);
            lights->Bound(m_bayWarnLamps[which], kOrigin + glm::vec3(-kBayHalf, -0.05f, kBayFront), kOrigin + glm::vec3(kBayHalf, kBayTop, kBayBack));
        }
        // And the outpost's, round where it stands, kept ready and aimed as each outpost has them when the ship
        // is there, off until then. Made now, with the ship's own and before any site's, so a site rebuilt never
        // takes them away.
        m_fieldLamps.clear();
        for (size_t i = 0; i < kFieldLamps; ++i)
        {
            m_fieldLamps.push_back(lights->AddLamp(kOrigin, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, kSpareFieldCircuit));
        }
        lights->SetPowered(kFieldCircuit, false);
        lights->SetPowered(kSpareFieldCircuit, false);
    }

    // The bay doors in its floor, and the shuttle standing on them nose forward, its ramp down aft.
    m_bayDoors.Build(scene, meshes, &physics, Vehicles::Load("hangar_doors"), Pose({0.0f, kDeck, (kDoorsFront + kDoorsBack) * 0.5f}), group,
                     "ship_bay_");
    // The doors shut keep the bay's light in: none of it on the ground under the ship.
    m_bayDoors.SetLevel(scene);
    m_shuttle.Build(scene, meshes, &physics, Vehicles::Load("shuttle"), Pose(kShuttleHome), group, "ship_shuttle_");
    // And a lamp lit in its cabin, which goes with it when it flies (the game moves it: ShuttleLamp).
    CinePose cabin;
    if (lights != nullptr && m_shuttle.Socket("lamp", cabin))
    {
        m_shuttleLamp = ShipSpec::AddShuttleLamp(*lights, cabin.position);
        lights->Place(scene, m_shuttleLamp, cabin.position, glm::vec3(0.0f, -1.0f, 0.0f));
        glm::vec3 low;
        glm::vec3 high;
        ShuttleCabinBounds(cabin, low, high);
        lights->Bound(m_shuttleLamp, low, high);
    }

    // What WorldObjects puts aboard: lockers down the gear room's hull side and ammunition by its bench. The kit is drawn
    // at the loadout locker.
    for (const float z : {0.45f, 1.57f, 2.69f})
    {
        m_placements.lockers.push_back({ToWorld({kHalf - 0.47f, kDeck, z}), glm::half_pi<float>()});
    }
    m_placements.ammoCrates.push_back({ToWorld({1.6f, kDeck, -2.75f}), 0.0f});
    m_placements.ammoCrates.push_back({ToWorld({2.6f, kDeck, -2.75f}), 0.0f});
    m_built = true;
    PRED_LOG_INFO(Gameplay, "The ship: {} bodies, {} entities", m_bodies.size(), m_entities.size());
}

void ShipMap::SetLook(Scene& scene, MeshLibrary& meshes, const ShipHullLook& look)
{
    if (look == m_look && m_hull.Built())
    {
        return;
    }
    m_look = look;
    if (!m_built)
    {
        return;
    }
    // Both outsides made again for it, where they are now.
    const CinePose home = m_hull.Home();
    const CinePose stage = m_stageHull.Home();
    const auto hull = std::make_shared<ModelAsset>(HullModel(m_look));
    m_hull.Clear(scene, nullptr);
    m_stageHull.Clear(scene, nullptr);
    m_hull.Build(scene, meshes, nullptr, hull, home, 0, "ship_hull_");
    m_stageHull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(HullModel(m_look, true)), stage, 0, "ship_stage_");
    // And the stair's flaps, in the paint.
    for (int which = 0; which < 2; ++which)
    {
        m_stairFlap[which].Clear(scene, nullptr);
        m_stairFlap[which].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairFlapModel(m_look.primary)), Pose(glm::vec3(0.0f)), 0,
                                 which == 0 ? "ship_stair_flap_" : "ship_stage_stair_flap_");
        FarVisible(scene, m_stairFlap[which]);
    }
    m_hullsFar = false;
    m_showSet = false;
    SetEngines(scene, m_burn);
}

namespace
{

// The boarding stair (its height and slot: kStairTop): the landing's outer edge (where the ramp hangs from it) and its inner
// end (a little way into the slot, held in it), how far down to the ground the ramp reaches and how far out, and how far in
// it slides when it is put away -- the ramp's end in past the slot's flap.
constexpr float kStairEdge = -5.3f;
constexpr float kStairInner = kPortSkin + 0.22f;
constexpr float kStairRun = 3.8f;
const float kStairDrop = kStairTop - (kFieldGround + 0.12f);
const float kStairLength = std::sqrt(kStairRun * kStairRun + kStairDrop * kStairDrop);
const float kStairSlope = std::atan2(kStairDrop, kStairRun);
const float kStairSlide = (kPortSkin + 0.07f) - (kStairEdge - kStairLength);
// How tall its rails stand, from the line they fold about.
constexpr float kStairRail = 0.95f;
// The legs. Each folds into a pod of its own under the belly -- the forward pair forward, the aft pair aft, clear of the stair and
// the bay doors -- its doors opening first; the strut swings down from its hinge, and the piston runs out of it to put the
// foot on the ground. The foot stays level all the way, folded flat in the pod or flat on the ground.
constexpr float kBelly = -kSlab - 0.4f;
constexpr float kPodDepth = 0.62f;
constexpr float kPodHalf = 0.42f;
constexpr float kPodLength = 1.75f;
constexpr float kPodBehind = 0.28f; // how far the pod runs on the other side of the hinge
constexpr float kLegTop = kBelly - 0.3f;
constexpr float kStrut = 0.72f;
constexpr float kFootThick = 0.14f;
constexpr float kFootHalf = 0.38f;
// How far the piston runs out, to put the foot on the ground: on the pad's top (KestrelStation::kSlabTop, as every outpost's), not
// sunk into it.
const float kPiston = (kLegTop - (kFieldGround + 0.12f)) - kStrut - kFootThick;
const glm::vec2 kLegs[] = {{-2.6f, -10.4f}, {2.6f, -10.4f}, {-5.0f, 15.4f}, {5.0f, 15.4f}};
// How long each takes to come down or go up: the gear, the stair round the rooms, and on the stage -- where a cinematic has only
// a moment between the ship's lifting and its legs being out of the way.
constexpr float kGearSeconds = 3.2f;
constexpr float kStairSeconds = 3.0f;
constexpr float kStageStairSeconds = 1.4f;

float Eased(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

glm::vec3 ShipMap::GearHinge(int leg)
{
    const glm::vec2 at = kLegs[std::clamp(leg, 0, 3)];
    return {at.x, kLegTop, at.y};
}

ModelAsset ShipMap::GearStrutModel()
{
    // The strut, hanging from its hinge: a knuckle across the top, the oleo body, a collar at its end where the piston leaves
    // it, and a ram down its back.
    ModelAsset model;
    model.name = "gear_strut";
    const glm::vec3 metal{0.42f, 0.43f, 0.44f};
    const glm::vec3 dark{0.15f, 0.16f, 0.17f};
    HullCylinder(model, "strut_knuckle", {0.0f, 0.0f, 0.0f}, 0.24f, 0.7f, {0.0f, 0.0f, 90.0f}, dark, 0.8f);
    HullCylinder(model, "strut_body", {0.0f, -kStrut * 0.5f, 0.0f}, 0.26f, kStrut, {0.0f, 0.0f, 0.0f}, metal, 0.85f);
    HullCylinder(model, "strut_collar", {0.0f, -kStrut + 0.05f, 0.0f}, 0.31f, 0.1f, {0.0f, 0.0f, 0.0f}, dark, 0.8f);
    HullBox(model, "strut_ram", {-0.06f, -kStrut * 0.85f, 0.15f}, {0.06f, -0.05f, 0.25f}, dark, 0.45f, 0.8f);
    Weathered(model);
    return model;
}

ModelAsset ShipMap::GearPistonModel()
{
    // The piston: polished, its end at the origin and the rest of it up inside the strut.
    ModelAsset model;
    model.name = "gear_piston";
    HullCylinder(model, "piston", {0.0f, kPiston * 0.5f + 0.02f, 0.0f}, 0.16f, kPiston + 0.04f, {0.0f, 0.0f, 0.0f}, {0.7f, 0.71f, 0.72f}, 0.95f);
    return model;
}

ModelAsset ShipMap::GearFootModel()
{
    // The foot under the piston's end: a ball joint and a broad pad, ridged underneath.
    ModelAsset model;
    model.name = "gear_foot";
    const glm::vec3 dark{0.15f, 0.16f, 0.17f};
    HullCylinder(model, "foot_joint", {0.0f, -0.04f, 0.0f}, 0.22f, 0.12f, {0.0f, 0.0f, 0.0f}, dark, 0.8f);
    HullBox(model, "foot_pad", {-kFootHalf, -kFootThick, -kFootHalf}, {kFootHalf, -0.07f, kFootHalf}, dark, 0.7f, 0.6f);
    HullBox(model, "foot_rim", {-kFootHalf - 0.03f, -kFootThick - 0.01f, -kFootHalf - 0.03f}, {kFootHalf + 0.03f, -kFootThick + 0.03f, kFootHalf + 0.03f},
            {0.30f, 0.31f, 0.32f}, 0.6f, 0.7f);
    Weathered(model);
    return model;
}

ModelAsset ShipMap::PodDoorModel(int side)
{
    // Half of a pod's underside, from the hinge along its outer edge across to the middle, the length of the pod.
    ModelAsset model;
    model.name = "gear_door";
    const float across = side == 0 ? kPodHalf : -kPodHalf;
    HullBox(model, "door_panel", {std::min(0.0f, across), -0.04f, -kPodLength * 0.5f}, {std::max(0.0f, across), 0.0f, kPodLength * 0.5f},
            {0.3f, 0.31f, 0.33f}, 0.6f, 0.4f);
    HullBox(model, "door_stripe", {std::min(0.0f, across * 0.15f), -0.045f, -kPodLength * 0.5f}, {std::max(0.0f, across * 0.15f), -0.04f, kPodLength * 0.5f},
            {0.72f, 0.55f, 0.1f}, 0.7f, 0.0f);
    Weathered(model);
    return model;
}

namespace
{

// Where along the pod its middle is, from the hinge: the way the leg folds.
float PodMiddle(int leg)
{
    const float way = leg < 2 ? -1.0f : 1.0f;
    return way * (kPodLength * 0.5f - kPodBehind);
}

} // namespace

void ShipMap::GearHousings(ModelAsset& hull)
{
    const glm::vec3 shell{0.24f, 0.25f, 0.27f};
    const glm::vec3 lining{0.07f, 0.075f, 0.08f};
    const float bottom = kBelly - kPodDepth;
    for (int leg = 0; leg < 4; ++leg)
    {
        const glm::vec3 hinge = GearHinge(leg);
        const float mid = hinge.z + PodMiddle(leg);
        const float z0 = mid - kPodLength * 0.5f;
        const float z1 = mid + kPodLength * 0.5f;
        const std::string n = "gear_pod" + std::to_string(leg);
        // Its sides and ends, open underneath where its doors are; dark inside.
        HullBox(hull, n + "_side_a", {hinge.x - kPodHalf - 0.07f, bottom, z0 - 0.07f}, {hinge.x - kPodHalf, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_side_b", {hinge.x + kPodHalf, bottom, z0 - 0.07f}, {hinge.x + kPodHalf + 0.07f, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_end_a", {hinge.x - kPodHalf, bottom, z0 - 0.07f}, {hinge.x + kPodHalf, kBelly + 0.02f, z0}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_end_b", {hinge.x - kPodHalf, bottom, z1}, {hinge.x + kPodHalf, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_lining", {hinge.x - kPodHalf, kBelly - 0.02f, z0}, {hinge.x + kPodHalf, kBelly + 0.01f, z1}, lining);
    }
    // The pods painted and worn like the rest of the hull.
    for (ModelPart& part : hull.parts)
    {
        if (part.name.rfind("gear_pod", 0) == 0 && part.name.find("_lining") == std::string::npos)
        {
            part.surface = "painted_metal";
            part.surfaceScale = 1.2f;
            part.surfaceOnThing = true;
            part.surfaceWear = 0.45f;
            part.roughness = 0.6f;
        }
    }
}

namespace
{

// The stair's two edges along the ship, the door's forward side and its aft.
const float kStairFrom = KestrelStation::kAirlockFrom - kStairWide;
const float kStairTo = KestrelStation::kAirlockTo + kStairWide;

// Which side of the stair a rail is on: along the door's forward edge (0) or its aft (1) -- the line it folds about, just
// outside the stair's stringer there.
float StairSide(int side)
{
    return side == 0 ? kStairFrom - 0.05f : kStairTo + 0.05f;
}

// A rail folded flat inwards across the stair (1) or standing (0): turned about the line along its foot.
glm::quat StairFold(int side, float folded)
{
    return glm::angleAxis((side == 0 ? 1.5707963f : -1.5707963f) * folded, glm::vec3(1.0f, 0.0f, 0.0f));
}

// Where the stanchions of a rail from x0 to x1 stand: one in from each end and as many between as keep them a little over a
// metre apart.
std::vector<float> StairStanchions(float x0, float x1)
{
    const float a = x0 + 0.12f;
    const float b = x1 - 0.12f;
    const int gaps = std::max(1, static_cast<int>(std::ceil((b - a) / 1.15f)));
    std::vector<float> at;
    for (int i = 0; i <= gaps; ++i)
    {
        at.push_back(a + (b - a) * static_cast<float>(i) / static_cast<float>(gaps));
    }
    return at;
}

// The frame of a piece of the stair from x0 to x1, level as built: a chequer-plate deck between two deep stringers, ribs and
// a keel under the deck, and the lugs either side its rails are hinged on. `deep0` and `deep1` are how far in from each end
// the stringers run their full depth, shallow beyond (where the ramp's end meets the ground and where it turns at its hinge).
void StairFrame(ModelAsset& model, float x0, float x1, float deep0, float deep1)
{
    const glm::vec3 deck{0.40f, 0.41f, 0.42f};
    const glm::vec3 frame{0.22f, 0.23f, 0.25f};
    const glm::vec3 under{0.13f, 0.135f, 0.14f};
    const float top = kStairTop;
    HullBox(model, "stair_deck", {x0, top - 0.05f, kStairFrom + 0.08f}, {x1, top, kStairTo - 0.08f}, deck, 0.5f, 0.75f);
    for (const float z : {kStairFrom, kStairTo - 0.08f})
    {
        HullBox(model, "stair_stringer", {x0 + deep0, top - 0.26f, z}, {x1 - deep1, top + 0.03f, z + 0.08f}, frame, 0.55f, 0.6f);
        if (deep0 > 0.0f)
        {
            HullBox(model, "stair_stringer", {x0, top - 0.08f, z}, {x0 + deep0, top + 0.03f, z + 0.08f}, frame, 0.55f, 0.6f);
        }
        if (deep1 > 0.0f)
        {
            HullBox(model, "stair_stringer", {x1 - deep1, top - 0.08f, z}, {x1, top + 0.03f, z + 0.08f}, frame, 0.55f, 0.6f);
        }
    }
    const float mid = (kStairFrom + kStairTo) * 0.5f;
    HullBox(model, "fx_stair_keel", {x0 + deep0, top - 0.19f, mid - 0.05f}, {x1 - deep1, top - 0.05f, mid + 0.05f}, under, 0.6f, 0.5f);
    for (float x = x0 + deep0 + 0.2f; x < x1 - deep1 - 0.1f; x += 0.65f)
    {
        HullBox(model, "fx_stair_rib", {x - 0.03f, top - 0.2f, kStairFrom + 0.08f}, {x + 0.03f, top - 0.05f, kStairTo - 0.08f}, under, 0.6f, 0.5f);
    }
}

// The lugs a rail from x0 to x1 is hinged on, from the stringer out to the line it folds about.
void StairLugs(ModelAsset& model, float x0, float x1)
{
    const glm::vec3 dark{0.15f, 0.16f, 0.17f};
    const float y = kStairTop + kStairPivot;
    for (const float x : StairStanchions(x0, x1))
    {
        HullBox(model, "fx_stair_lug", {x - 0.045f, y - 0.035f, kStairFrom - 0.09f}, {x + 0.045f, y + 0.035f, kStairFrom}, dark, 0.5f, 0.7f);
        HullBox(model, "fx_stair_lug", {x - 0.045f, y - 0.035f, kStairTo}, {x + 0.045f, y + 0.035f, kStairTo + 0.09f}, dark, 0.5f, 0.7f);
    }
}

// A rail from x0 to x1 along one side, standing, as it is built: a hazard-yellow top bar, a bar along its foot on the hinge,
// a mid rail, stanchions.
void StairRail(ModelAsset& model, int side, float x0, float x1)
{
    const glm::vec3 steel{0.36f, 0.38f, 0.40f};
    const glm::vec3 hazard{0.80f, 0.62f, 0.12f};
    const float z = StairSide(side);
    const float y = kStairTop + kStairPivot;
    HullBox(model, "stair_rail", {x0, y + kStairRail - 0.05f, z - 0.035f}, {x1, y + kStairRail, z + 0.035f}, hazard, 0.6f, 0.3f);
    HullBox(model, "fx_stair_rail_mid", {x0 + 0.12f, y + kStairRail * 0.5f - 0.02f, z - 0.018f}, {x1 - 0.12f, y + kStairRail * 0.5f + 0.02f, z + 0.018f}, steel,
            0.5f, 0.7f);
    HullBox(model, "fx_stair_rail_foot", {x0 + 0.05f, y - 0.02f, z - 0.02f}, {x1 - 0.05f, y + 0.02f, z + 0.02f}, steel, 0.5f, 0.7f);
    for (const float x : StairStanchions(x0, x1))
    {
        HullBox(model, "stair_stanchion", {x - 0.025f, y, z - 0.025f}, {x + 0.025f, y + kStairRail - 0.05f, z + 0.025f}, steel, 0.5f, 0.7f);
    }
}

// The landing's rail runs from its outer edge to a little short of the skin.
constexpr float kLandingRailEnd = kPortSkin - 0.06f;

} // namespace

ModelAsset ShipMap::StairLandingModel()
{
    // The landing, out of the slot under the door, its inner end held in it: its frame, a lip across its outer edge, the
    // runners it slides on underneath, the barrel the ramp turns on, and the lugs its rails are hinged on.
    ModelAsset model;
    model.name = "stair_landing";
    const glm::vec3 dark{0.15f, 0.16f, 0.17f};
    StairFrame(model, kStairEdge, kStairInner, 0.0f, 0.0f);
    HullBox(model, "fx_stair_landing_end", {kStairEdge + 0.01f, kStairTop - 0.22f, kStairFrom + 0.08f}, {kStairEdge + 0.09f, kStairTop - 0.05f, kStairTo - 0.08f},
            dark, 0.5f, 0.7f);
    for (const float z : {kStairFrom + 0.35f, kStairTo - 0.45f})
    {
        HullBox(model, "fx_stair_runner", {kStairEdge + 0.15f, kStairTop - 0.27f, z}, {kStairInner, kStairTop - 0.19f, z + 0.1f}, dark, 0.4f, 0.8f);
    }
    HullCylinder(model, "fx_stair_hinge", {kStairEdge, kStairTop - 0.09f, (kStairFrom + kStairTo) * 0.5f}, 0.1f, kStairTo - kStairFrom - 0.3f,
                 {90.0f, 0.0f, 0.0f}, dark, 0.7f);
    StairLugs(model, kStairEdge, kLandingRailEnd);
    Weathered(model);
    return model;
}

ModelAsset ShipMap::StairPostModel(int side)
{
    // The landing's rail on one side, from its outer edge to the skin.
    ModelAsset model;
    model.name = "stair_post";
    StairRail(model, side, kStairEdge, kLandingRailEnd);
    Weathered(model);
    return model;
}

ModelAsset ShipMap::StairRailModel(int side)
{
    // The ramp's rail on one side, built level with the ramp, as it is.
    ModelAsset model;
    model.name = "stair_rail";
    StairRail(model, side, kStairEdge - kStairLength, kStairEdge);
    Weathered(model);
    return model;
}

ModelAsset ShipMap::StairRampModel()
{
    // The ramp out from the landing's edge, level as built (it is swung down to the ground: UpdateFittings): its frame, shallow
    // at its foot (where it meets the ground) and its head (where it turns), hazard treads across it, rubber feet at its foot,
    // and the lugs its rails are hinged on -- which are pieces of their own (StairRailModel), that fold.
    ModelAsset model;
    model.name = "stair_ramp";
    const glm::vec3 hazard{0.80f, 0.62f, 0.12f};
    const glm::vec3 rubber{0.06f, 0.06f, 0.065f};
    const float foot = kStairEdge - kStairLength;
    StairFrame(model, foot, kStairEdge, 0.5f, 0.18f);
    const int treads = 14;
    for (int i = 0; i < treads; ++i)
    {
        const float x = foot + 0.3f + (kStairLength - 0.5f) * (static_cast<float>(i) + 0.5f) / static_cast<float>(treads);
        HullBox(model, "fx_stair_tread", {x - 0.045f, kStairTop + 0.004f, kStairFrom + 0.12f}, {x + 0.045f, kStairTop + 0.022f, kStairTo - 0.12f},
                hazard * 0.75f, 0.75f);
    }
    for (const float z : {kStairFrom + 0.1f, kStairTo - 0.4f})
    {
        HullBox(model, "fx_stair_foot", {foot + 0.02f, kStairTop - 0.1f, z}, {foot + 0.3f, kStairTop - 0.05f, z + 0.3f}, rubber, 0.95f, 0.0f);
    }
    StairLugs(model, foot, kStairEdge);
    Weathered(model);
    return model;
}

ModelAsset ShipMap::StairFlapModel(const glm::vec3& paint)
{
    // The flap over the stair's slot, hinged along its foot (here, at the origin), a little in from the skin when it is shut;
    // a hazard stripe along its top.
    ModelAsset model;
    model.name = "stair_flap";
    const float high = kStairSlotTop - kStairSlotLow - 0.006f;
    HullBox(model, "stair_flap", {0.005f, 0.003f, kStairSlotFrom + 0.008f}, {0.045f, high, kStairSlotTo - 0.008f}, paint, 0.55f, 0.55f);
    HullBox(model, "fx_stair_flap_stripe", {0.001f, high - 0.07f, kStairSlotFrom + 0.06f}, {0.006f, high - 0.03f, kStairSlotTo - 0.06f},
            {0.80f, 0.62f, 0.12f}, 0.6f, 0.3f);
    Weathered(model);
    return model;
}

void ShipMap::SetGear(bool rooms, bool stage)
{
    m_gearWanted[0] = rooms;
    m_gearWanted[1] = stage;
}

void ShipMap::SnapStage()
{
    m_gearDown[1] = m_gearWanted[1] ? 1.0f : 0.0f;
    m_stairOut[1] = m_stairWanted[1] ? 1.0f : 0.0f;
}

void ShipMap::SetStair(bool rooms, bool stage)
{
    m_stairWanted[0] = rooms;
    m_stairWanted[1] = stage;
}

void ShipMap::UpdateFittings(Scene& scene, MeshLibrary& meshes, float dt)
{
    if (!m_built)
    {
        return;
    }
    // The outpost's beacons: a short flash about every second and a third, each at its own moment.
    m_beaconClock += dt;
    for (size_t i = 0; i < m_fieldBeacons.size(); ++i)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_fieldBeacons[i]))
        {
            const float phase = std::fmod(static_cast<float>(i) * 0.618034f, 1.0f);
            const float t = std::fmod(m_beaconClock * 0.75f + phase, 1.0f);
            renderer->visible = m_fieldShown && (!m_showingStage || m_stageAtShip) && t < 0.14f;
        }
    }
    // The first time where they are wanted at once: a campaign begun on the ground starts with its gear down and the stair out.
    for (int which = 0; which < 2; ++which)
    {
        const float stairSeconds = which == 0 ? kStairSeconds : kStageStairSeconds;
        if (!m_fittingsSet)
        {
            m_gearDown[which] = m_gearWanted[which] ? 1.0f : 0.0f;
            m_stairOut[which] = m_stairWanted[which] ? 1.0f : 0.0f;
        }
        m_gearDown[which] = std::clamp(m_gearDown[which] + (m_gearWanted[which] ? dt : -dt) / kGearSeconds, 0.0f, 1.0f);
        m_stairOut[which] = std::clamp(m_stairOut[which] + (m_stairWanted[which] ? dt : -dt) / stairSeconds, 0.0f, 1.0f);
    }
    m_fittingsSet = true;
    // Round the rooms the stair is walked on: solid all the way out, and only then.
    const bool solid = m_stairOut[0] >= 1.0f;
    if (solid != m_stairSolid)
    {
        m_stairSolid = solid;
        m_stairLanding[0].Clear(scene, m_physics);
        m_stairRamp[0].Clear(scene, m_physics);
        PhysicsWorld* physics = solid ? m_physics : nullptr;
        const CinePose home = Pose(glm::vec3(0.0f));
        m_stairLanding[0].Build(scene, meshes, physics, std::make_shared<ModelAsset>(StairLandingModel()), home, m_group, "ship_stair_landing_");
        CinePose ramp = home;
        ramp.position = home.Apply({kStairEdge, kStairTop, 0.0f});
        ramp.rotation = glm::angleAxis(kStairSlope, glm::vec3(0.0f, 0.0f, 1.0f));
        ramp.position -= ramp.rotation * glm::vec3(kStairEdge, kStairTop, 0.0f);
        m_stairRamp[0].Build(scene, meshes, physics, std::make_shared<ModelAsset>(StairRampModel()), ramp, m_group, "ship_stair_ramp_");
        FarVisible(scene, m_stairLanding[0]);
        FarVisible(scene, m_stairRamp[0]);
        for (int side = 0; side < 2; ++side)
        {
            m_stairRails[0][side].Clear(scene, m_physics);
            m_stairPosts[0][side].Clear(scene, m_physics);
            m_stairRails[0][side].Build(scene, meshes, physics, std::make_shared<ModelAsset>(StairRailModel(side)), ramp, m_group,
                                        "ship_stair_rail" + std::to_string(side) + "_");
            m_stairPosts[0][side].Build(scene, meshes, physics, std::make_shared<ModelAsset>(StairPostModel(side)), home, m_group,
                                        "ship_stair_post" + std::to_string(side) + "_");
            FarVisible(scene, m_stairRails[0][side]);
            FarVisible(scene, m_stairPosts[0][side]);
        }
    }
}

void ShipMap::PlaceFittings(Scene& scene)
{
    // (Where the ship is shown this frame -- after a cinematic has moved it: placed before, the gear and the stair were where the ship
    // had been the frame before, trailing it through every take-off and landing -- you, 2026-11-30; FIX 840.)
    if (!m_built)
    {
        return;
    }
    ShowFittings(scene, 0);
    ShowFittings(scene, 1);
}

void ShipMap::ShowFittings(Scene& scene, int which)
{
    // Wherever its ship is shown -- the stage's flying -- and hidden with it.
    const VehicleProp& hull = which == 0 ? m_hull : m_stageHull;
    const CinePose ship = hull.Shown();
    const CinePose home = which == 0 ? Pose(glm::vec3(0.0f)) : CinePose{kStage, {1.0f, 0.0f, 0.0f, 0.0f}};
    // From the ship's own frame (as its home has it) to where the ship is shown.
    const glm::quat turn = ship.rotation * glm::inverse(home.rotation);
    const auto place = [&](const glm::vec3& local, const glm::quat& rotation)
    {
        const glm::vec3 atHome = home.Apply(local);
        return CinePose{ship.position + turn * (atHome - home.position), turn * home.rotation * rotation};
    };
    const bool hidden = hull.Hidden();
    // The legs, coming down: the pod's doors opening, the strut swinging down out of it, then the piston running out to put the
    // foot on the ground (a little past, and settling); going up the same backwards. All the way up, doors shut, nothing shows.
    const float t = m_gearDown[which];
    const float doors = Eased(t / 0.22f) * 1.8f;
    const float fold = (1.0f - Eased((t - 0.16f) / 0.5f)) * 1.5707963f;
    const float run = Eased((t - 0.62f) / 0.3f);
    const float settle = t > 0.9f ? 0.025f * std::sin((t - 0.9f) / 0.1f * 3.14159265f) : 0.0f;
    const float extension = run * kPiston + settle;
    const bool stowed = t <= 0.0f;
    for (int leg = 0; leg < 4; ++leg)
    {
        const glm::vec3 hinge = GearHinge(leg);
        const glm::quat swing = glm::angleAxis(leg < 2 ? fold : -fold, glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 end = hinge + swing * glm::vec3(0.0f, -kStrut - extension, 0.0f);
        for (VehicleProp* prop : {&m_struts[which][leg], &m_pistons[which][leg], &m_feet[which][leg]})
        {
            prop->SetHidden(scene, hidden || stowed);
        }
        m_struts[which][leg].Show(scene, place(hinge, swing));
        m_pistons[which][leg].Show(scene, place(end, swing));
        m_feet[which][leg].Show(scene, place(end, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
        // The doors, either side of the pod's underside, hinged along its outer edges.
        const float mid = PodMiddle(leg);
        for (int side = 0; side < 2; ++side)
        {
            const float edge = side == 0 ? -kPodHalf : kPodHalf;
            const glm::vec3 at = glm::vec3(hinge.x + edge, kBelly - kPodDepth, hinge.z + mid);
            m_podDoors[which][leg][side].SetHidden(scene, hidden);
            m_podDoors[which][leg][side].Show(scene, place(at, glm::angleAxis(side == 0 ? -doors : doors, glm::vec3(0.0f, 0.0f, 1.0f))));
        }
    }
    // The stair, coming out: the flap over its slot under the door swinging down flat against the side, the stair sliding
    // straight out of the slot at the height it stands (never up or down), its rails standing up, then the ramp swinging down
    // from level to the ground. Put away it goes the other way -- the ramp up level, the rails folded flat across it, slid in
    // under the floor and the flap shut over it -- and, all the way in, only the flap is drawn.
    const float out = m_stairOut[which];
    const float flap = Eased(out / 0.13f) * 3.14159265f;
    const float slide = (1.0f - Eased((out - 0.11f) / 0.41f)) * kStairSlide;
    const float folded = 1.0f - Eased((out - 0.52f) / 0.16f);
    const float swing = Eased((out - 0.68f) / 0.32f) * kStairSlope;
    const glm::vec3 shift{slide, 0.0f, 0.0f};
    const bool away = out <= 0.0f;
    m_stairFlap[which].SetHidden(scene, hidden);
    m_stairFlap[which].Show(scene, place({kPortSkin, kStairSlotLow, 0.0f}, glm::angleAxis(flap, glm::vec3(0.0f, 0.0f, 1.0f))));
    m_stairLanding[which].SetHidden(scene, hidden || away);
    m_stairRamp[which].SetHidden(scene, hidden || away);
    m_stairLanding[which].Show(scene, place(shift, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
    const glm::quat tilt = glm::angleAxis(swing, glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::vec3 hinge{kStairEdge, kStairTop, 0.0f};
    const glm::vec3 rampAt = shift + hinge - tilt * hinge;
    m_stairRamp[which].Show(scene, place(rampAt, tilt));
    // Each rail turned about the line along its foot, on the ramp's lugs or the landing's.
    for (int side = 0; side < 2; ++side)
    {
        const glm::quat railFold = StairFold(side, folded);
        const glm::vec3 foot{0.0f, kStairTop + kStairPivot, StairSide(side)};
        m_stairRails[which][side].SetHidden(scene, hidden || away);
        m_stairPosts[which][side].SetHidden(scene, hidden || away);
        m_stairRails[which][side].Show(scene, place(rampAt + tilt * (foot - railFold * foot), tilt * railFold));
        m_stairPosts[which][side].Show(scene, place(shift + (foot - railFold * foot), railFold));
    }
}

std::vector<glm::vec4> ShipMap::DeckPlan(int deck)
{
    if (deck != 0)
    {
        return {};
    }
    return {{-kHalf, kNose, kHalf, kOpsFront},           {-kHalf, kOpsFront, kHalf, kCrewFront}, {-kCorridor, kCrewFront, kCorridor, kBayFront},
            {-kHalf, kCrewFront, -kCorridor, kBayFront}, {kCorridor, kCrewFront, kHalf, kBayFront}, {-kBayHalf, kBayFront, kBayHalf, kBayBack},
            {-kHalf, kBayBack, kHalf, kStern}};
}

bool ShipMap::Contains(const glm::vec3& point) const
{
    const glm::vec2 d{point.x - kOrigin.x, point.z - kOrigin.z};
    const glm::vec2 s{point.x - kStage.x, point.z - kStage.z};
    return m_built && (glm::dot(d, d) < kReach * kReach || glm::dot(s, s) < kStageReach * kStageReach);
}

bool ShipMap::InHangar(const glm::vec3& point) const
{
    const glm::vec3 local = point - kOrigin;
    return m_built && local.x > -kBayHalf && local.x < kBayHalf && local.z > kBayFront && local.z < kBayBack && local.y > kDeck - 0.5f &&
           local.y < kBayTop;
}

glm::vec3 ShipMap::Spawn(uint8_t player) const
{
    // In the ops room, aft of the navigation table, two rows of four, looking forward at the screens.
    // (A little to starboard of the middle: the airlock's chamber takes the port side of the room.)
    const float x = -1.3f + static_cast<float>(player % 4) * 1.0f;
    const float z = -5.6f + static_cast<float>((player / 4) % 2) * 0.9f;
    return ToWorld({x, kDeck + 0.1f, z});
}

float ShipMap::SpawnYaw() const
{
    return 0.0f;
}

CinePose ShipMap::LoadoutLocker() const
{
    // The middle of its screen, on its face, turned to look out into the gear room (-x), across from the room's door.
    return Pose({kHalf - 0.565f, kDeck + 1.5f, -1.0f}, 90.0f);
}

bool ShipMap::Aboard(const glm::vec3& point)
{
    const glm::vec3 local = point - kOrigin;
    if (local.y < -0.6f || local.y > kBayTop)
    {
        return false;
    }
    for (const glm::vec4& room : DeckPlan(0))
    {
        if (local.x >= room.x && local.x <= room.z && local.z >= room.y && local.z <= room.w)
        {
            return true;
        }
    }
    return false;
}

bool ShipMap::InDoorway(const glm::vec3& point)
{
    const glm::vec3 local = point - kOrigin;
    return local.y > -0.6f && local.y < kDoorTop && local.x > -kHalf - kWallT - 0.5f && local.x < -kHalf + 0.5f &&
           local.z > KestrelStation::kAirlockFrom - 0.35f && local.z < KestrelStation::kAirlockTo + 0.35f;
}

CinePose ShipMap::AirlockControl(int which) const
{
    // In the chamber: on the hull's inside, aft of the hatch, at hand height, facing into the chamber. Outside: on the hull just
    // aft of the hatch, facing out. In the ops room: on the chamber's inboard wall aft of the inner door, facing the room.
    switch (which)
    {
    case 0: return Pose({-kHalf + 0.03f, kDeck + 1.25f, KestrelStation::kAirlockTo + 0.3f}, -90.0f);
    case 1: return Pose({-kHalf - kWallT - 0.3f, kDeck + 1.25f, KestrelStation::kAirlockTo + 0.35f}, 90.0f);
    default: return Pose({kLockWall + kLockWallT * 0.5f + 0.03f, kDeck + 1.25f, kInnerTo + 0.35f}, -90.0f);
    }
}

CinePose ShipMap::Helm() const
{
    return Pose({0.0f, kDeck + 0.765f, kNose + 0.45f}, 0.0f);
}

std::vector<ShipMap::Panel> ShipMap::Panels() const
{
    // Set into a console: the picture facing up, its top away from whoever stands or sits at it (yaw: which way that is), and
    // tipped up towards them, as cockpit screens are -- lying flat, it showed them the daylight from the windscreen instead of
    // its picture. Raised by as much as its far edge rises, so its near edge sits on the console.
    constexpr float kTilt = 25.0f;
    const auto flat = [](const glm::vec3& local, float yawDegrees, float high)
    {
        CinePose pose = Pose(local + glm::vec3(0.0f, high * 0.5f * std::sin(glm::radians(kTilt)), 0.0f), yawDegrees);
        pose.rotation = pose.rotation * glm::angleAxis(glm::radians(kTilt - 90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        return pose;
    };
    std::vector<Panel> panels;
    // The helm: either side of its course screen, where the ship is and where it is going to port, its contracts to starboard,
    // read from the seats in front of them. Only what is true and wanted (you, 2026-12-07: no screens of made-up readings).
    const float helmTop = kDeck + 0.752f;
    panels.push_back({PanelPage::Navigation, flat({-1.5f, helmTop, kNose + 0.42f}, 0.0f, 0.46f), {0.82f, 0.46f}});
    panels.push_back({PanelPage::Comms, flat({1.5f, helmTop, kNose + 0.42f}, 0.0f, 0.46f), {0.82f, 0.46f}});
    // On the port wall aft of the boarding hatch, the hatch's own; and in the bay, beside where the crew come in.
    // The airlock's, on the chamber's face to the ops room, over the inner door's control.
    panels.push_back({PanelPage::Hatch, Pose({kLockWall + kLockWallT * 0.5f + 0.05f, kDeck + 1.75f, -5.75f}, -90.0f), {0.7f, 0.44f}});
    // The bay's beside its forward pressure door, on the bay side, where whoever is going to the shuttle passes it.
    panels.push_back({PanelPage::Bay, Pose({-2.3f, kDeck + 1.6f, kBayFront + 0.05f}, 0.0f), {1.2f, 0.72f}});
    return panels;
}

CinePose ShipMap::BriefingConsole() const
{
    // The navigation table in the middle of the ops room, its front aft, towards where people come in and stand.
    return Pose({0.0f, kDeck, -8.6f}, 180.0f);
}

void ShipMap::LightBayDoors(Scene& scene, LevelLights& lights)
{
    // Open by how far a door has turned down from lying flat.
    bool open = false;
    if (const Transform* door = scene.GetTransform(m_bayDoors.Part("door_left")))
    {
        open = glm::dot(door->rotation * glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)) < 0.995f;
    }
    if (open == m_bayLitOpen)
    {
        return;
    }
    m_bayLitOpen = open;
    for (const int index : m_bayFloods)
    {
        lights.Bound(index, kOrigin + glm::vec3(-kBayHalf - 0.2f, open ? -5.0f : -0.05f, kBayFront),
                     kOrigin + glm::vec3(kBayHalf + 0.2f, kBayTop, kBayBack));
    }
}

CinePose ShipMap::OpsTerminal() const
{
    // On the starboard wall forward of the bench, over its desk, facing across the room (-x).
    return Pose({kHalf - 0.035f, kDeck + 1.62f, -9.2f}, 90.0f);
}

CinePose ShipMap::BriefingScreen(int index, float& width) const
{
    width = kScreenWidth;
    return Pose({index == 0 ? -kScreenX : kScreenX, kScreenY, kOpsFront + kWallT * 0.5f + 0.05f});
}

void ShipMap::ShowFor(Scene& scene, const glm::vec3& eye)
{
    if (!m_built)
    {
        return;
    }
    // Both outsides are to be seen however far off they go -- flying away into the distance. And the stage's, its gear and its stair,
    // even where its inside is not drawn: filmed standing where the ship stands, its rooms hidden (PredationGame's hidden places).
    if (!m_hullsFar)
    {
        m_hullsFar = true;
        for (VehicleProp* hull : {&m_hull, &m_stageHull})
        {
            for (const ModelPart& part : hull->Model()->parts)
            {
                if (MeshRenderer* renderer = scene.GetMeshRenderer(hull->Part(part.name)))
                {
                    renderer->farVisible = true;
                    renderer->ignoresHiddenRegions = hull == &m_stageHull;
                }
            }
        }
        std::vector<VehicleProp*> stage{&m_stairLanding[1], &m_stairRamp[1], &m_stairFlap[1]};
        for (int i = 0; i < 4; ++i)
        {
            stage.insert(stage.end(), {&m_struts[1][i], &m_pistons[1][i], &m_feet[1][i], &m_podDoors[1][i][0], &m_podDoors[1][i][1]});
        }
        for (int i = 0; i < 2; ++i)
        {
            stage.insert(stage.end(), {&m_stairRails[1][i], &m_stairPosts[1][i]});
        }
        for (VehicleProp* prop : stage)
        {
            if (!prop->Built())
            {
                continue;
            }
            for (const ModelPart& part : prop->Model()->parts)
            {
                if (MeshRenderer* renderer = scene.GetMeshRenderer(prop->Part(part.name)))
                {
                    renderer->ignoresHiddenRegions = true;
                }
            }
        }
    }
    // (Or the stage where the ship stands, taking off or setting down: SetStageAtShip.)
    const bool stage = m_stageAtShip || glm::distance(eye, kStage) < glm::distance(eye, kOrigin);
    if (m_showSet && stage == m_showingStage)
    {
        return;
    }
    m_showSet = true;
    m_showingStage = stage;
    // Looking at the stage: its ship, and nothing of the one everybody is standing in -- rooms, bay, shuttle and all.
    m_stageHull.SetHidden(scene, !stage);
    m_hull.SetHidden(scene, stage);
    if (m_field.Built())
    {
        m_field.SetHidden(scene, !m_fieldShown || (stage && !m_stageAtShip));
        m_fieldDressing.SetHidden(scene, !m_fieldShown || (stage && !m_stageAtShip));
    }
    if (m_airlock.Built())
    {
        m_airlock.SetHidden(scene, stage);
    }
    if (m_airlockInner.Built())
    {
        m_airlockInner.SetHidden(scene, stage);
    }
    for (PressureDoor& door : m_pressureDoors)
    {
        if (door.prop.Built())
        {
            door.prop.SetHidden(scene, stage);
        }
    }

    m_shuttle.SetHidden(scene, stage);
    m_bayDoors.SetHidden(scene, stage);
    for (const Entity entity : m_entities)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->visible = !stage;
        }
    }
    for (Speck& speck : m_dust)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(speck.entity))
        {
            renderer->visible = m_dustShown && !stage;
        }
    }
}

void ShipMap::UpdateDust(Scene& scene, MeshLibrary& meshes, float speed, float dt)
{
    if (!m_built)
    {
        return;
    }
    // Round the ship, never inside it: its outside's box, and a little more, is kept clear.
    AABB hull;
    hull.min = glm::vec3(-8.0f, -4.0f, -24.0f);
    hull.max = glm::vec3(8.0f, 9.0f, 34.0f);
    if (m_hull.Built())
    {
        bool any = false;
        for (const ModelPart& part : m_hull.Model()->parts)
        {
            if (part.shape == PartShape::Mesh)
            {
                continue;
            }
            const glm::vec3 half = part.size * 0.5f;
            const glm::vec3 lo = part.position - half;
            const glm::vec3 hi = part.position + half;
            hull.min = any ? glm::min(hull.min, lo) : lo;
            hull.max = any ? glm::max(hull.max, hi) : hi;
            any = true;
        }
    }
    const glm::vec3 clearLo = hull.min - glm::vec3(4.0f);
    const glm::vec3 clearHi = hull.max + glm::vec3(4.0f);
    // A frame along the ship, bow first: dust is laid out across it and moves back down it.
    const glm::vec3 along{0.0f, 0.0f, -1.0f};
    const glm::vec3 sideways = glm::normalize(glm::cross(along, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 up = glm::cross(sideways, along);
    const float reach = std::max(glm::length(hull.min), glm::length(hull.max)) + 220.0f; // how far ahead and behind
    const float across = std::max(std::abs(clearLo.x), std::abs(clearHi.x)) + 60.0f;
    const float over = std::max(std::abs(clearLo.y), std::abs(clearHi.y)) + 40.0f;
    const auto random = [this]()
    {
        m_dustSeed = m_dustSeed * 1664525u + 1013904223u;
        return static_cast<float>(m_dustSeed >> 8) / static_cast<float>(1u << 24);
    };
    const auto place = [&](Speck& speck, float distance)
    {
        for (int tries = 0; tries < 16; ++tries)
        {
            speck.at = sideways * glm::mix(-across, across, random()) + up * glm::mix(-over, over, random()) + along * distance;
            // Across the ship only: it travels the ship's whole length, so a lane that crosses the hull's outline anywhere
            // goes straight through the rooms.
            const bool inside = speck.at.x > clearLo.x && speck.at.x < clearHi.x && speck.at.y > clearLo.y && speck.at.y < clearHi.y;
            if (!inside)
            {
                return;
            }
        }
        speck.at += sideways * (across * 2.0f);
    };
    if (m_dust.empty())
    {
        const MeshHandle mesh = meshes.Upload(Primitives::Box({0.05f, 0.05f, kDustLength}), "ship_dust");
        const Material glow = Material::Emissive(kDustColour, kDustGlow);
        for (int i = 0; i < 700; ++i)
        {
            Speck speck;
            speck.entity = scene.CreateMeshEntity("ship_dust", Transform{}, mesh, glow);
            if (MeshRenderer* renderer = scene.GetMeshRenderer(speck.entity))
            {
                renderer->castsShadow = false;
                renderer->blocksSky = false;
                renderer->visible = false;
            }
            place(speck, glm::mix(-reach, reach, random()));
            m_dust.push_back(speck);
        }
    }
    const bool show = speed > 0.0f;
    if (show != m_dustShown)
    {
        m_dustShown = show;
        for (Speck& speck : m_dust)
        {
            if (MeshRenderer* renderer = scene.GetMeshRenderer(speck.entity))
            {
                renderer->visible = show && !m_showingStage;
            }
        }
    }
    if (!show)
    {
        return;
    }
    // The ship goes forward: what it passes goes back past it, and comes round again ahead of it -- drawn as the eye catches
    // it, a streak as long as it goes in a moment (a mote, slow; a long line, fast) and the fainter the slower, so a ship
    // drifting does not look as though it were racing.
    const glm::quat lie = glm::rotation(glm::vec3(0.0f, 0.0f, -1.0f), along);
    const float streak = std::clamp(speed * 0.03f, 0.08f, kDustLength * 1.3f) / kDustLength;
    const float fade = glm::smoothstep(3.0f, 70.0f, speed);
    for (Speck& speck : m_dust)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(speck.entity))
        {
            renderer->material.baseColor = kDustColour * fade;
            renderer->material.emissive = kDustColour * (kDustGlow * fade);
        }
        speck.at -= along * (speed * dt);
        const float distance = glm::dot(speck.at, along);
        if (distance < -reach)
        {
            place(speck, reach + (distance + reach));
        }
        if (Transform* transform = scene.GetTransform(speck.entity))
        {
            transform->position = kOrigin + speck.at;
            transform->rotation = lie;
            transform->scale = glm::vec3(1.0f, 1.0f, streak);
        }
    }
}

void ShipMap::SetEngines(Scene& scene, float burn)
{
    m_burn = std::clamp(burn, 0.0f, 1.0f);
    for (VehicleProp* hull : {&m_hull, &m_stageHull})
    {
        if (!hull->Built())
        {
            continue;
        }
        for (const ModelPart& part : hull->Model()->parts)
        {
            if (part.name.rfind("fx_engine_glow", 0) != 0)
            {
                continue;
            }
            if (MeshRenderer* renderer = scene.GetMeshRenderer(hull->Part(part.name)))
            {
                renderer->material.emissive = part.color * (part.emissive + m_burn * 7.0f);
            }
        }
    }
}

void ShipMap::Anchors(std::map<std::string, CinePose>& anchors) const
{
    if (!m_built)
    {
        return;
    }
    anchors["ship"] = Pose(glm::vec3(0.0f));
    anchors["hangar"] = Pose({0.0f, kDeck, (kDoorsFront + kDoorsBack) * 0.5f});
    anchors["ship_shuttle_home"] = m_shuttle.Home();
    anchors["cockpit"] = Pose({0.0f, kDeck, -14.5f});
    anchors["briefing"] = Pose({0.0f, kDeck, -8.0f});
    anchors["engines"] = Pose({0.0f, 1.3f, kStern + 6.0f});
    anchors["stage"] = {m_stageAtShip ? kOrigin : kStage, {1.0f, 0.0f, 0.0f, 0.0f}};
}

} // namespace pred
