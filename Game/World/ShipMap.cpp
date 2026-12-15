#include "Game/World/ShipMap.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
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
#include <cmath>
#include <utility>
#include <vector>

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
        {&kWall, "ship_panel", 10.0f, 0.1f},       {&kWallDark, "ship_panel", 10.0f, 0.1f},       {&kCeiling, "ship_panel", 10.0f, 0.1f},
        {&kBayWall, "bay_panel", 8.0f, 0.2f},       {&kFrame, "helmet_composite", 0.8f, 0.0f},          {&kRib, "helmet_composite", 0.8f, 0.0f},
        {&kPipe, "pipe_steel", 1.0f, 0.3f},
        {&kFurniture, "helmet_composite", 0.8f, 0.0f},  {&kTableTop, "tabletop", 1.0f, 0.3f},        {&kCushion, "fabric_cushion", 0.8f, 0.3f},
        {&kMattress, "fabric_cushion", 0.8f, 0.3f}, {&kHullDark, "helmet_composite", 0.8f, 0.0f},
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
    // A flight of stairs, solid as it is shaped (FacilityMap's are made the same way).
    void Stairs(const char* name, const ShipLayout::Flight& flight, const Material& material)
    {
        const Transform transform = At(flight.foot, glm::degrees(flight.yaw));
        const float steps = static_cast<float>(flight.steps);
        m_map.AddMesh(name, transform, Primitives::Stairs(flight.steps, flight.width, flight.rise / steps, flight.run / steps), Laid(material), true);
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
constexpr float kNose = -17.0f;      // where the cockpit's sides end and the nose begins (its floor running on into it)
constexpr float kNoseFloor = -19.05f; // how far forward the cockpit's floor goes, into the nose under the windscreen
constexpr float kOpsFront = -11.5f;  // cockpit | ops room
constexpr float kCrewFront = -4.0f;  // ops room | crew section
constexpr float kBayFront = 3.5f;    // crew section | bay
constexpr float kBayBack = 19.5f;    // bay | engine room
constexpr float kStern = 24.5f;      // the engine room's back wall
// The corridor down the crew section, between the bunks and the loadout room.
constexpr float kCorridor = 0.8f;
constexpr float kPartition = 0.1f;
// The rooms either side of the corridor: to port the bunks, then the galley aft of them, a wall across between them; to starboard the
// loadout room, the whole length (the air tanks the bay is pumped into at its aft end). And each room's door off the corridor.
constexpr float kBunksBack = 0.45f;
constexpr Opening kBunksDoor{-1.6f, -0.4f, 0.0f, kDoorTop};
constexpr Opening kGalleyDoor{0.9f, 1.9f, 0.0f, kDoorTop};
constexpr Opening kGearDoor{-1.6f, -0.4f, 0.0f, kDoorTop};
// The portholes in the port side: over the upper berths, and over the galley's counter.
constexpr Opening kPortholes[] = {{-2.75f, -2.25f, 1.35f, 1.85f}, {1.55f, 2.05f, 1.35f, 1.85f}};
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
// The cockpit's side windows (its windscreen is in the nose, the hull's model).
constexpr Opening kSideWindow{-16.3f, -13.0f, 1.0f, 2.1f};
// The two screens on the ops room's forward wall, either side of the door.
constexpr float kScreenWidth = 2.4f;

void BayDressing(Builder& b);
void HatchFrame(Builder& b);
float Eased(float t);

// The other side of one of the bay's walls: lined as the room it is in is, not in the bay's heavy studded panels.
void LineBayWall(Builder& b, const glm::vec3& lo, const glm::vec3& hi)
{
    constexpr float kLining = 0.006f;
    if (hi.z < kBayFront + 0.01f)
    {
        b.Shape("ship_wall_lining", {lo.x, lo.y, lo.z - kLining}, {hi.x, hi.y, lo.z}, kWall);
    }
    else if (lo.z > kBayBack - 0.01f)
    {
        b.Shape("ship_wall_lining", {lo.x, lo.y, hi.z}, {hi.x, hi.y, hi.z + kLining}, kWall);
    }
    else if (hi.x < -kBayHalf + 0.01f)
    {
        b.Shape("ship_wall_lining", {lo.x - kLining, lo.y, lo.z}, {lo.x, hi.y, hi.z}, kWall);
    }
    else if (lo.x > kBayHalf - 0.01f)
    {
        b.Shape("ship_wall_lining", {hi.x, lo.y, lo.z}, {hi.x + kLining, hi.y, hi.z}, kWall);
    }
}

void BuildStructure(Builder& b)
{
    const float outer = kHalf + kWallT;
    const float bayOuter = kBayHalf + kWallT;
    // --- Floors and roofs ---------------------------------------------------------------------------------------
    // Tread plate underfoot, the bay's worn darker.
    const Material deck = Surfaces::Apply(kDeckPlate, "deck_plate", 1.6f, 0.6f);
    const Material bayDeck = Surfaces::Apply(kBayDeck, "deck_plate", 1.6f, 0.6f);
    // (The cockpit's floor on into the nose is the fittings' model's, the shape of the nose; solid here.)
    b.Solid("ship_deck", {-outer, -kSlab, kNose}, {outer, 0.0f, kBayFront - kWallT}, deck);
    b.Barrier({-kHalf, -0.3f, kNoseFloor}, {kHalf, 0.0f, kNose});
    b.Solid("ship_deck", {-bayOuter, -kSlab, kBayFront - kWallT}, {bayOuter, 0.0f, kDoorsFront}, bayDeck);
    b.Solid("ship_deck", {-bayOuter, -kSlab, kDoorsBack}, {bayOuter, 0.0f, kBayBack + kWallT}, bayDeck);
    b.Solid("ship_deck", {-bayOuter, -kSlab, kDoorsFront}, {-kDoorsHalfX, 0.0f, kDoorsBack}, bayDeck);
    b.Solid("ship_deck", {kDoorsHalfX, -kSlab, kDoorsFront}, {bayOuter, 0.0f, kDoorsBack}, bayDeck);
    b.Solid("ship_deck", {-outer, -kSlab, kBayBack + kWallT}, {outer, 0.0f, kStern + kWallT}, deck);
    b.Solid("ship_roof", {-outer, kTop, kNose}, {outer, kRoof, kBayFront - kWallT}, kCeiling);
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
        b.Barrier({-body, kRoof, kNose}, {body, kRoof + 0.33f, 0.6f});
        // (Over the galley the roof rises into the bay's fairing, promise_hull.py's SHOULDER: in two steps up it.)
        b.Barrier({-body, kRoof, 0.6f}, {body, kRoof + 0.85f, 1.4f});
        b.Barrier({-body, kRoof, 1.4f}, {body, kRoof + 1.4f, bayFront});
        b.Barrier({-bay, kBayRoof, bayFront}, {bay, kBayRoof + 0.23f, bayBack});
        b.Barrier({-body, kRoof, bayBack}, {body, kRoof + 0.33f, kStern + kWallT + skin + 0.1f});
    }

    // --- The outside walls of the crew sections and the engine room -------------------------------------------------
    // The nose (HullModel: the body raked forward and in to a blunt prow under its sloping windscreen, promise_hull.py's NOSE), open
    // to the cockpit (you, 2026-12-07: walk right up to the windscreen): solid in steps just inside its skin -- under the floor,
    // along its sides, over the heads of anybody in it -- and all of it ahead of the floor's end, where the helm is.
    {
        struct Step
        {
            float from, to, half, low, high, side, roof;
        };
        constexpr Step kNoseSteps[] = {{-18.4f, kNose, 3.75f, -0.85f, 2.95f, kHalf, 2.75f}, {kNoseFloor, -18.4f, 3.3f, -0.6f, 2.3f, 3.1f, 2.15f}};
        for (const Step& step : kNoseSteps)
        {
            b.Barrier({-step.half, step.low, step.from}, {step.half, -0.3f, step.to});
            b.Barrier({-step.half, step.roof, step.from}, {step.half, step.high, step.to});
            b.Barrier({-step.half, 0.0f, step.from}, {-step.side, step.roof, step.to});
            b.Barrier({step.side, 0.0f, step.from}, {step.half, step.roof, step.to});
        }
        b.Barrier({-3.3f, -0.6f, -19.4f}, {3.3f, 1.7f, kNoseFloor});
        b.Barrier({-2.7f, -0.35f, -20.1f}, {2.7f, 0.8f, -19.4f});
        b.Barrier({-1.85f, -0.05f, -20.75f}, {1.85f, 0.45f, -20.1f});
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
            for (const Opening& porthole : kPortholes)
            {
                gaps.push_back(porthole);
                b.Barrier({x0, porthole.bottom, porthole.from}, {x1, porthole.top, porthole.to});
            }
        }
        b.WallZ("ship_wall", kNose, kBayFront - kWallT, x0, x1, 0.0f, kTop, gaps, kWall);
        b.Barrier({x0, kSideWindow.bottom, kSideWindow.from}, {x1, kSideWindow.top, kSideWindow.to});
        b.Solid("ship_wall", {x0, 0.0f, kBayBack + kWallT}, {x1, kTop, kStern}, kWall);
    }
    b.Solid("ship_wall", {-outer, 0.0f, kStern}, {outer, kTop, kStern + kWallT}, kWall);
    // The side windows' frames: mullions, so they read as windows rather than holes.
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
    for (const float z0 : {kBayFront - kWallT, kBayBack})
    {
        LineBayWall(b, {-kHalf, 0.0f, z0}, {-kDoorHalf, kTop, z0 + kWallT});
        LineBayWall(b, {kDoorHalf, 0.0f, z0}, {kHalf, kTop, z0 + kWallT});
        LineBayWall(b, {-kDoorHalf, kDoorTop, z0}, {kDoorHalf, kTop, z0 + kWallT});
    }
    // The pressure doors' frames on both faces of their bulkheads, and the slot each slides into (to port: PressureDoorModel), dark in
    // the doorway's side -- so the door is seen to go into the wall, not through it.
    for (const float z0 : {kBayFront - kWallT, kBayBack})
    {
        const float z1 = z0 + kWallT;
        for (const float face : {z0, z1})
        {
            const float out = face == z0 ? -0.03f : 0.03f;
            const float a = std::min(face, face + out);
            const float c = std::max(face, face + out);
            b.Shape("ship_door_frame", {-kDoorHalf - 0.14f, 0.0f, a}, {-kDoorHalf + 0.02f, kDoorTop + 0.14f, c}, kFrame);
            b.Shape("ship_door_frame", {kDoorHalf - 0.02f, 0.0f, a}, {kDoorHalf + 0.14f, kDoorTop + 0.14f, c}, kFrame);
            b.Shape("ship_door_frame", {-kDoorHalf + 0.02f, kDoorTop - 0.02f, a}, {kDoorHalf - 0.02f, kDoorTop + 0.14f, c}, kFrame);
        }
        b.Decal("ship_door_slot", {-kDoorHalf - 0.002f, 0.0f, z0 + 0.03f}, {-kDoorHalf + 0.004f, kDoorTop + 0.05f, z1 - 0.03f}, Glow(glm::vec3(0.02f), 0.0f));
    }

    // --- The crew section: the corridor down its middle, and the walls between the rooms either side of it -----------------
    b.WallZ("ship_partition", kCrewFront + kWallT * 0.5f, kBayFront - kWallT, -kCorridor - kPartition, -kCorridor, 0.0f, kTop, {kBunksDoor, kGalleyDoor}, kWall);
    b.WallZ("ship_partition", kCrewFront + kWallT * 0.5f, kBayFront - kWallT, kCorridor, kCorridor + kPartition, 0.0f, kTop, {kGearDoor}, kWall);
    b.WallX("ship_partition", -kHalf, -kCorridor - kPartition, kBunksBack, kBunksBack + kPartition, 0.0f, kTop, {}, kWall);

    // --- The bay: its walls, ribs down them and girders over it ---------------------------------------------------
    for (const float side : {-1.0f, 1.0f})
    {
        const float x0 = side < 0.0f ? -bayOuter : kBayHalf;
        const float x1 = side < 0.0f ? -kBayHalf : bayOuter;
        b.Solid("ship_bay_wall", {x0, 0.0f, kBayFront}, {x1, kBayTop, kBayBack}, kBayWall);
    }
    BayDressing(b);
}

// A later ship's rooms, as Builder builds them from its model's markers (ShipLayout), finished as the starter's are (you, 2026-12-08:
// every ship the same colour design, to be customised later): the walls, the floors and ceilings, glass in the windows, frames round
// the doorways, and the flights of stairs.
void BuildLayout(Builder& b, const ShipLayout& layout)
{
    const Material& wall = Laid(kWall);
    const Material& bayWall = Laid(kBayWall);
    const Material deck = Surfaces::Apply(kDeckPlate, "deck_plate", 1.6f, 0.6f);
    const Material bayDeck = Surfaces::Apply(kBayDeck, "deck_plate", 1.6f, 0.6f);
    const Material& ceiling = Laid(kCeiling);
    const Material& frame = Laid(kFrame);
    for (const ShipLayout::Wall& piece : layout.Walls())
    {
        b.Solid(piece.bay ? "ship_bay_wall" : "ship_wall", piece.min, piece.max, piece.bay ? bayWall : wall);
        if (piece.bay)
        {
            LineBayWall(b, piece.min, piece.max);
        }
    }
    for (const ShipLayout::Slab& slab : layout.Slabs())
    {
        b.Solid(slab.floor ? "ship_deck" : "ship_roof", slab.min, slab.max, slab.floor ? (slab.bay ? bayDeck : deck) : ceiling);
    }
    for (const ShipLayout::Box& window : layout.windows)
    {
        b.Barrier(window.min, window.max);
    }
    // A frame round each doorway on both faces of its wall (the hatch's is its own: HatchFrame).
    for (const ShipLayout::Box& door : layout.doors)
    {
        if (door.name == "door_hatch")
        {
            continue;
        }
        const glm::vec3 size = door.max - door.min;
        const bool acrossZ = size.z <= size.x; // its wall runs along x, and it is walked through along z
        const float a0 = acrossZ ? door.min.x : door.min.z;
        const float a1 = acrossZ ? door.max.x : door.max.z;
        const float top = door.max.y;
        for (const float face : {acrossZ ? door.min.z : door.min.x, acrossZ ? door.max.z : door.max.x})
        {
            const float out = face == (acrossZ ? door.min.z : door.min.x) ? -0.03f : 0.03f;
            const float f0 = std::min(face, face + out);
            const float f1 = std::max(face, face + out);
            const auto piece = [&](float u0, float u1, float y0, float y1)
            {
                if (acrossZ)
                {
                    b.Shape("ship_door_frame", {u0, y0, f0}, {u1, y1, f1}, frame);
                }
                else
                {
                    b.Shape("ship_door_frame", {f0, y0, u0}, {f1, y1, u1}, frame);
                }
            };
            piece(a0 - 0.14f, a0 + 0.02f, door.min.y, top + 0.14f);
            piece(a1 - 0.02f, a1 + 0.14f, door.min.y, top + 0.14f);
            piece(a0 + 0.02f, a1 - 0.02f, top - 0.02f, top + 0.14f);
        }
        // A pressure door's slot, dark in the doorway's port side, that it slides into.
        if (door.name.rfind("door_pressure", 0) == 0)
        {
            b.Decal("ship_door_slot", {-kDoorHalf - 0.002f, 0.0f, door.min.z + 0.03f}, {-kDoorHalf + 0.004f, kDoorTop + 0.05f, door.max.z - 0.03f},
                    Glow(glm::vec3(0.02f), 0.0f));
        }
    }
    const Material treads = Surfaces::Apply(kRib, "metal_grate", 0.8f, 0.5f);
    for (const ShipLayout::Flight& flight : layout.flights)
    {
        b.Stairs("ship_stairs", flight, treads);
    }
}

// The bay's own: ribs down its walls and girders over it, hazard paint round its floor doors and the shaft under them lined, and the
// pressure doors' frames on both faces of their bulkheads -- the same bay in every ship, the shuttle being the same.
void BayDressing(Builder& b)
{
    for (const float side : {-1.0f, 1.0f})
    {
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
    b.Shape("ship_bay_shaft", {-kDoorsHalfX - 0.05f, -0.9f, kDoorsFront - 0.05f}, {kDoorsHalfX + 0.05f, -kSlab, kDoorsFront}, kHullDark);
    b.Shape("ship_bay_shaft", {-kDoorsHalfX - 0.05f, -0.9f, kDoorsBack}, {kDoorsHalfX + 0.05f, -kSlab, kDoorsBack + 0.05f}, kHullDark);
}

// The hatch's frame inside, and the slot it slides aft into (HatchModel), dark in the doorway's aft side; the door's lamp over it.
void HatchFrame(Builder& b)
{
    const float from = KestrelStation::kAirlockFrom;
    const float to = KestrelStation::kAirlockTo;
    const float x = -kHalf;
    b.Shape("ship_door_frame", {x, 0.0f, from - 0.14f}, {x + 0.03f, kDoorTop + 0.14f, from + 0.02f}, kFrame);
    b.Shape("ship_door_frame", {x, 0.0f, to - 0.02f}, {x + 0.03f, kDoorTop + 0.14f, to + 0.14f}, kFrame);
    b.Shape("ship_door_frame", {x, kDoorTop - 0.02f, from + 0.02f}, {x + 0.03f, kDoorTop + 0.14f, to - 0.02f}, kFrame);
    b.Decal("ship_door_slot", {x - kWallT + 0.02f, 0.0f, to - 0.004f}, {x - 0.02f, kDoorTop + 0.01f, to + 0.002f}, Glow(glm::vec3(0.02f), 0.0f));
    b.Decal("ship_hatch_lamp", {x + 0.03f, kDoorTop + 0.2f, from + 0.45f}, {x + 0.05f, kDoorTop + 0.28f, to - 0.45f}, Glow({1.0f, 0.45f, 0.12f}, 2.0f));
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

} // namespace

namespace
{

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

namespace
{

// The ship's models, by name, read once: its hull and its fittings (Blender, Assets/Models/Ships). Missing, an empty model and an
// error said -- the rooms still stand, built by the game.
std::shared_ptr<const ModelAsset> ShipModel(const std::string& name)
{
    static std::map<std::string, std::shared_ptr<const ModelAsset>> read;
    std::shared_ptr<const ModelAsset>& model = read[name];
    if (model == nullptr)
    {
        std::shared_ptr<ModelAsset> loaded = Vehicles::Load(name);
        if (loaded == nullptr)
        {
            PRED_LOG_ERROR(Gameplay, "The ship's model {} is missing (Assets/Models/Ships): build it with its script in Assets/Models/Source/Ships", name);
            loaded = std::make_shared<ModelAsset>();
            loaded->name = name;
        }
        model = loaded;
    }
    return model;
}

// The kind of ship it is (ShipMap::SetKind), and each later kind's rooms as its model lays them out, read once.
const ShipKind* g_kind = &kShipKinds[0];

const ShipLayout* LayoutOf(const ShipKind& kind)
{
    if (kind.starter)
    {
        return nullptr;
    }
    static std::map<std::string, ShipLayout> read;
    const auto found = read.find(kind.id);
    if (found != read.end())
    {
        return &found->second;
    }
    return &(read[kind.id] = ShipLayout::Read(*ShipModel(kind.interiorModel)));
}

// How much stouter this kind's gear is than the starter's (ShipLayout::gearScale).
float GearScale()
{
    const ShipLayout* layout = LayoutOf(*g_kind);
    return layout != nullptr ? layout->gearScale : 1.0f;
}

// A fitting of the gear made as stout as this kind's: broader and deeper, never taller (its height is the ground's).
void Stout(ModelAsset& model)
{
    const float scale = GearScale();
    for (ModelPart& part : model.parts)
    {
        part.position.x *= scale;
        part.position.z *= scale;
        part.size.x *= scale;
        part.size.z *= scale;
    }
}

// A part's shape where it is in its model, as a mesh: to be placed with another model's parts.
MeshData PartMesh(const ModelPart& part)
{
    const ModelAsset none;
    MeshData out;
    out.Append(none.BuildPartMesh(part), part.LocalMatrix());
    return out;
}

// A ramp turned to run down the way it does: its own +z that way.
glm::quat RampTurn(const ShipLayout::Ramp& ramp)
{
    return glm::angleAxis(std::atan2(ramp.down.x, ramp.down.z), glm::vec3(0.0f, 1.0f, 0.0f));
}

// How high the ground is from its hinge: the pad's top (KestrelStation::kSlabTop, as the legs' is).
float RampGround(const ShipLayout::Ramp& ramp)
{
    return kFieldGround + 0.12f - ramp.hinge.y;
}

// Whether a part of the hull's model or the rooms' is on the ship with this look (its name's start: "driveN_" at drive tier N and
// up, "driveltN_" under it, "sensorsN_" at sensor tier N and up, "slotN_key_" with that module in slot N -- "empty", none), and its
// name without that.
bool ShownForLook(std::string& name, const ShipHullLook& look)
{
    if (name.rfind("slot", 0) == 0 && name.size() > 4 && std::isdigit(static_cast<unsigned char>(name[4])))
    {
        const size_t keyFrom = name.find('_') + 1;
        const size_t keyTo = name.find('_', keyFrom);
        if (keyFrom == 0 || keyTo == std::string::npos)
        {
            return false;
        }
        const size_t slot = static_cast<size_t>(std::atoi(name.c_str() + 4)) - 1;
        const std::string key = name.substr(keyFrom, keyTo - keyFrom);
        name = name.substr(keyTo + 1);
        const bool empty = slot >= look.modules.size() || look.modules[slot].empty();
        return empty ? key == "empty" : key == look.modules[slot];
    }
    const auto tier = [&](const char* prefix, int have, bool under)
    {
        const size_t length = std::char_traits<char>::length(prefix);
        if (name.rfind(prefix, 0) != 0 || name.size() <= length || !std::isdigit(static_cast<unsigned char>(name[length])))
        {
            return 0; // not this kind
        }
        const int wanted = name[length] - '0';
        const size_t end = name.find('_', length);
        name = end == std::string::npos ? std::string() : name.substr(end + 1);
        return (under ? have < wanted : have >= wanted) ? 1 : -1;
    };
    for (const auto& [prefix, have, under] : {std::tuple{"drivelt", look.drive, true}, std::tuple{"drive", look.drive, false},
                                              std::tuple{"sensors", look.sensors, false}})
    {
        const int shown = tier(prefix, have, under);
        if (shown != 0)
        {
            return shown > 0;
        }
    }
    return true;
}

} // namespace

bool ShipMap::PartShown(std::string& name, const ShipHullLook& look)
{
    return ShownForLook(name, look);
}

std::vector<glm::vec3> ShipMap::SlotPlaces()
{
    static const ShipKind* kind = nullptr;
    static std::vector<glm::vec3> places;
    if (kind != g_kind)
    {
        kind = g_kind;
        places.clear();
        const auto rooms = ShipModel(g_kind->interiorModel);
        for (int slot = 1; slot <= g_kind->slots && rooms != nullptr; ++slot)
        {
            // (By everything any module puts there.)
            const std::string prefix = "slot" + std::to_string(slot) + "_";
            glm::vec3 low(1.0e9f);
            glm::vec3 high(-1.0e9f);
            for (const ModelPart& part : rooms->parts)
            {
                if (part.name.rfind(prefix, 0) == 0)
                {
                    const glm::mat4 place = part.LocalMatrix();
                    for (const MeshVertex& vertex : rooms->BuildPartMesh(part).vertices)
                    {
                        const glm::vec3 at(place * glm::vec4(vertex.position, 1.0f));
                        low = glm::min(low, at);
                        high = glm::max(high, at);
                    }
                }
            }
            places.emplace_back((low.x + high.x) * 0.5f, high.y, (low.z + high.z) * 0.5f);
        }
    }
    return places;
}

ModelAsset ShipMap::FittingsModel(const ShipHullLook& look)
{
    ModelAsset model = *ShipModel(g_kind->interiorModel);
    std::erase_if(model.parts, [&](ModelPart& part) { return !ShownForLook(part.name, look); });
    return model;
}

void ShipMap::ClearFittings(Scene& scene)
{
    m_fittings.Clear(scene, nullptr);
    for (const BodyHandle body : m_fittingBodies)
    {
        m_physics->DestroyBody(body);
    }
    m_fittingBodies.clear();
    m_suitLocker.Clear(scene, nullptr);
    for (VehicleProp& control : m_hatchControls)
    {
        control.Clear(scene, nullptr);
    }
    for (const BodyHandle body : m_suitLockerBodies)
    {
        m_physics->DestroyBody(body);
    }
    m_suitLockerBodies.clear();
}

void ShipMap::BuildFittings(Scene& scene, MeshLibrary& meshes)
{
    // What is in the rooms (Blender: Assets/Models/Source/Ships): drawn as it is modelled, gathered by what it is made of; solid
    // where its solid_ boxes are.
    ClearFittings(scene);
    // Every place to sit, in the model's order whatever is in the slots (so one's number is its own).
    m_chairs.clear();
    ++m_chairsMade;
    for (const ModelSocket& socket : ShipModel(g_kind->interiorModel)->sockets)
    {
        std::string name = socket.name;
        const bool here = ShownForLook(name, m_look);
        if (name.rfind("sit", 0) == 0)
        {
            const float floor = ShipLayout::DeckFloor(static_cast<int>(std::floor(socket.position.y / ShipLayout::kDeckStep)));
            m_chairs.push_back({{kOrigin + socket.position, socket.Rotation()}, socket.position.y - floor, here});
        }
    }
    const auto model = std::make_shared<ModelAsset>(FittingsModel(m_look));
    m_fittings.SetMerged(true);
    m_fittings.Build(scene, meshes, nullptr, model, Pose(glm::vec3(0.0f)), 0, "ship_fittings_");
    const auto makeSolid = [&](const ModelAsset& from, const CinePose& at, std::vector<BodyHandle>& bodies)
    {
        for (const ModelPart& part : from.parts)
        {
            if (part.name.rfind("solid_", 0) != 0 || part.shape != PartShape::Mesh || part.mesh.vertices.empty())
            {
                continue;
            }
            const AABB box = part.mesh.ComputeBounds();
            Transform where;
            where.position = at.Apply((box.min + box.max) * 0.5f);
            where.rotation = at.rotation;
            const BodyHandle body = m_physics->CreateBox(glm::max((box.max - box.min) * 0.5f, glm::vec3(0.005f)), where, BodyMotion::Static);
            m_physics->SetOverlapGroup(body, m_group);
            m_physics->SetTag(body, Surfaces::StepOfSet("", true));
            bodies.push_back(body);
        }
    };
    makeSolid(*model, Pose(glm::vec3(0.0f)), m_fittingBodies);
    // The suit locker (Phase 9): the same in every ship, stood where hers has its place.
    const auto locker = std::make_shared<ModelAsset>(*ShipModel("suit_locker"));
    m_suitLocker.SetMerged(true);
    m_suitLocker.Build(scene, meshes, nullptr, locker, SuitLocker(), 0, "ship_suit_locker_");
    makeSolid(*locker, SuitLocker(), m_suitLockerBodies);
    // And the controls her way in is worked from.
    const auto control = std::make_shared<ModelAsset>(*ShipModel("door_control"));
    for (int which = 0; which < kHatchControls; ++which)
    {
        m_hatchControls[which].Build(scene, meshes, nullptr, control, HatchControl(which), 0, "hatch_control_" + std::to_string(which) + "_");
    }
}

namespace
{

// The flap over a later kind's way in, where her skin was cut for headroom (hullkit.py's notch).
constexpr const char* kWayFlap = "fx_wayflap_";

// A part of her hull in the campaign's paint.
void Paint(ModelPart& part, const ShipHullLook& look)
{
    if (part.name.find("paint_primary") != std::string::npos)
    {
        part.color = look.primary;
    }
    else if (part.name.find("paint_secondary") != std::string::npos)
    {
        part.color = look.secondary;
    }
    else if (part.name.find("paint_accent") != std::string::npos)
    {
        part.color = look.accent;
    }
}

} // namespace

ModelAsset ShipMap::HullModel(const ShipHullLook& look, bool stage)
{
    // The modelled outside (Assets/Models/Source/Ships/promise_hull.py), in the ship's frame round its rooms: what its upgrades put
    // on it for this look, its paint in the campaign's colours. Then the game's own pieces of it, which belong to what moves: the
    // boarding door's linings and the stair's slot, the legs' pods, and on the stage the rooms' dark core, lit glass and the hatch.
    ModelAsset model;
    model.name = "ship_hull";
    for (const ModelPart& from : ShipModel(g_kind->hullModel)->parts)
    {
        std::string partName = from.name;
        // ("stage_": only on the stage, where there are no rooms behind it -- the windscreen's lit glass.)
        if (partName.rfind("stage_", 0) == 0)
        {
            if (!stage)
            {
                continue;
            }
            partName = partName.substr(6);
        }
        // (The flap over the way in is shut on the stage; round the rooms it swings: WayFlap.)
        if (!ShownForLook(partName, look) || (!stage && partName.rfind(kWayFlap, 0) == 0))
        {
            continue;
        }
        ModelPart part = from;
        part.name = partName;
        Paint(part, look);
        model.parts.push_back(std::move(part));
    }
    int count = 0;
    const auto name = [&](const char* stem) { return std::string(stem) + "_" + std::to_string(count++); };
    const glm::vec3 dark{0.12f, 0.12f, 0.13f};
    const glm::vec3 accent = look.accent;
    const float outer = kHalf + kWallT;
    const float bayOuter = kBayHalf + kWallT;
    const float skinX = -(outer + 0.25f); // the body's side, where the door is (the model's)
    if (g_kind->starter)
    {
        // The boarding door's opening lined, the skin to the wall, its sill a block of its own; the stair's slot under it dark
        // inside, its roof and floor and ends, and at its back (in the floor, where nothing of the rooms is) a wall the stair goes
        // in through.
        const float doorFrom = KestrelStation::kAirlockFrom - 0.02f;
        const float doorTo = KestrelStation::kAirlockTo + 0.02f;
        HullBox(model, name("door_sill"), {skinX, kStairSlotTop, doorFrom}, {-outer, -0.02f, doorTo}, dark, 0.6f, 0.6f);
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
        // The windows' and the portholes' openings lined, the skin to the wall, so nothing is seen past their edges: inside the
        // opening (back to back with the skin's and the wall's own edges there, never in a plane with one facing the same way).
        for (const float s : {-1.0f, 1.0f})
        {
            if (!g_kind->starter)
            {
                break; // (a later kind's windows are lined in its model)
            }
            const float x0 = s < 0.0f ? skinX + 0.003f : outer;
            const float x1 = s < 0.0f ? -outer : -skinX - 0.003f;
            const auto line = [&](const Opening& o)
            {
                constexpr float t = 0.03f;
                HullBox(model, name("window_lining"), {x0, o.bottom, o.from}, {x1, o.bottom + t, o.to}, dark, 0.7f, 0.5f);
                HullBox(model, name("window_lining"), {x0, o.top - t, o.from}, {x1, o.top, o.to}, dark, 0.7f, 0.5f);
                HullBox(model, name("window_lining"), {x0 + 0.002f, o.bottom + t, o.from}, {x1 - 0.002f, o.top - t, o.from + t}, dark, 0.7f, 0.5f);
                HullBox(model, name("window_lining"), {x0 + 0.002f, o.bottom + t, o.to - t}, {x1 - 0.002f, o.top - t, o.to}, dark, 0.7f, 0.5f);
            };
            line(kSideWindow);
            if (s < 0.0f)
            {
                for (const Opening& porthole : kPortholes)
                {
                    line(porthole);
                }
            }
        }
    }

    if (stage && !g_kind->starter)
    {
        // A later kind's rooms on the stage: a dark box for each, out to the middle of its walls (where the next one's meets it), so
        // every window and gap in the hull shows a dark inside; its lit glass is its model's (stage_). Its ramps shut.
        const glm::vec3 coreColour{0.05f, 0.05f, 0.06f};
        constexpr float half = ShipLayout::kWall * 0.5f;
        for (const ShipLayout::Room& room : LayoutOf(*g_kind)->rooms)
        {
            const float bottom = room.low == 0 ? -kSlab + 0.05f : room.min.y - 0.02f;
            const float top = ShipLayout::DeckFloor(room.high + 1) - 0.02f;
            HullBox(model, name("core"), {room.min.x - half, bottom, room.min.z - half}, {room.max.x + half, top, room.max.z + half}, coreColour, 0.9f);
        }
        for (const ShipLayout::Ramp& ramp : LayoutOf(*g_kind)->ramps)
        {
            const glm::mat4 home = glm::translate(glm::mat4(1.0f), ramp.hinge) * glm::mat4_cast(RampTurn(ramp));
            for (const WayIn::Piece& piece : WayIn::Build(ramp, RampGround(ramp), look.primary).pieces)
            {
                if (piece.lit)
                {
                    continue; // (its lights are out, shut)
                }
                const CinePose shut = piece.at(0.0f);
                const glm::mat4 at = home * glm::translate(glm::mat4(1.0f), shut.position) * glm::mat4_cast(shut.rotation);
                for (const ModelPart& part : piece.model.parts)
                {
                    ModelPart placed = part;
                    placed.name = name(part.name.c_str());
                    placed.shape = PartShape::Mesh;
                    placed.mesh.Clear();
                    placed.mesh.Append(PartMesh(part), at);
                    placed.position = glm::vec3(0.0f);
                    placed.rotation = glm::vec3(0.0f);
                    placed.size = glm::vec3(1.0f);
                    model.parts.push_back(std::move(placed));
                }
            }
        }
    }
    else if (stage)
    {
        // What the rooms are on the stage: a dark core just inside the walls -- the cockpit and crew sections, the bay, the
        // engine room, each meeting the next back to back -- so the bay doors' shaft and every other gap shows a dark inside.
        const glm::vec3 coreColour{0.05f, 0.05f, 0.06f};
        const float front = kNose - kWallT;
        const float coreBay = kBayFront - kWallT - 0.08f;
        const float coreAft = kBayBack + kWallT + 0.08f;
        HullBox(model, name("core"), {-outer + 0.05f, -kSlab + 0.05f, front + 0.05f}, {outer - 0.05f, kRoof - 0.05f, coreBay}, coreColour, 0.9f);
        HullBox(model, name("core"), {-bayOuter + 0.05f, -kSlab + 0.05f, coreBay}, {bayOuter - 0.05f, kBayRoof - 0.05f, coreAft}, coreColour, 0.9f);
        HullBox(model, name("core"), {-outer + 0.05f, -kSlab + 0.05f, coreAft}, {outer - 0.05f, kRoof - 0.05f, kStern + kWallT - 0.05f}, coreColour, 0.9f);
        // The cockpit's side windows and the portholes lit from within (its windscreen's glass is the model's); the boarding
        // door shut.
        const glm::vec3 lit{0.55f, 0.45f, 0.3f};
        // (Inside the openings' linings, clear of them.)
        constexpr float in = 0.035f;
        for (const float s : {-1.0f, 1.0f})
        {
            const float x0 = s < 0.0f ? -outer - 0.04f : outer + 0.02f;
            HullBox(model, name("fx_glass"), {x0, kSideWindow.bottom + in, kSideWindow.from + in}, {x0 + 0.02f, kSideWindow.top - in, kSideWindow.to - in}, lit, 0.2f,
                    0.0f, 0.6f);
        }
        for (const Opening& porthole : kPortholes)
        {
            HullBox(model, name("fx_glass"), {-outer - 0.04f, porthole.bottom + in, porthole.from + in}, {-outer - 0.02f, porthole.top - in, porthole.to - in}, lit,
                    0.2f, 0.0f, 0.6f);
        }
        for (const ModelPart& part : HatchModel().parts)
        {
            model.parts.push_back(part);
            model.parts.back().name = name(part.name.c_str());
        }
    }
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

namespace
{
// The starter's hatch opening: its bolts drawn over the first of it, then the panel away into the wall.
constexpr const char* kHatchClip = "open";
constexpr float kHatchUnbolts = 0.22f;
constexpr float kHatchSeconds = 1.15f;
} // namespace

ModelAsset ShipMap::HatchModel()
{
    // The boarding door's hatch: a heavy panel inside the wall's thickness (never on either face of it, so it never shares
    // one), with a band of hazard paint across it, that slides aft into its pocket in the wall to open.
    ModelAsset model;
    model.name = "hatch";
    const float x0 = -kHalf - kWallT + 0.03f;
    const float x1 = -kHalf - 0.03f;
    HullBox(model, "airlock_hatch", {x0, 0.0f, KestrelStation::kAirlockFrom}, {x1, kDoorTop, KestrelStation::kAirlockTo}, {0.24f, 0.25f, 0.26f}, 0.6f, 0.6f);
    HullBox(model, "airlock_stripe", {x1, 1.0f, KestrelStation::kAirlockFrom + 0.1f}, {x1 + 0.01f, 1.12f, KestrelStation::kAirlockTo - 0.1f},
            {0.8f, 0.6f, 0.12f}, 0.6f);
    HullBox(model, "airlock_stripe_out", {x0 - 0.01f, 1.0f, KestrelStation::kAirlockFrom + 0.1f}, {x0, 1.12f, KestrelStation::kAirlockTo - 0.1f},
            {0.8f, 0.6f, 0.12f}, 0.6f);
    // Its bolts, two bars across it into the frame, drawn back before it moves: all of it in from the wall's face, as it slides into it.
    AnimationClip open;
    open.name = kHatchClip;
    open.duration = 1.0f;
    for (const float y : {0.55f, 1.75f})
    {
        const std::string name = "hatch_bolt_" + std::to_string(static_cast<int>(y * 100.0f));
        HullBox(model, name, {x1 + 0.001f, y - 0.045f, KestrelStation::kAirlockFrom - 0.1f}, {x1 + 0.024f, y + 0.045f, KestrelStation::kAirlockFrom + 0.5f}, {0.5f, 0.5f, 0.5f},
                0.35f, 0.8f);
        HullBox(model, "hatch_bolt_keep", {x1 + 0.0005f, y - 0.07f, KestrelStation::kAirlockFrom + 0.2f}, {x1 + 0.028f, y + 0.07f, KestrelStation::kAirlockFrom + 0.3f},
                {0.15f, 0.16f, 0.17f}, 0.6f, 0.6f);
        AnimationKey shut;
        AnimationKey drawn;
        drawn.time = kHatchUnbolts;
        drawn.position = {0.0f, 0.0f, 0.12f};
        open.tracks.push_back({name, {shut, drawn}});
    }
    model.clips.push_back(open);
    return model;
}

bool ShipMap::WayFlap(const ShipLayout::Ramp& ramp, WayIn::Piece& piece) const
{
    const std::shared_ptr<const ModelAsset> hull = ShipModel(g_kind->hullModel);
    const ModelSocket* hinge = hull->FindSocket("wayflap_hinge");
    const ModelSocket* edge = hull->FindSocket("wayflap_edge");
    if (hinge == nullptr || edge == nullptr)
    {
        return false;
    }
    // Her parts of it, in the way in's own frame, as its other pieces are.
    const glm::quat back = glm::inverse(RampTurn(ramp));
    const glm::mat4 to = glm::mat4_cast(back) * glm::translate(glm::mat4(1.0f), -ramp.hinge);
    piece.model.name = std::string("wayflap_") + g_kind->id;
    for (const ModelPart& from : hull->parts)
    {
        if (from.name.rfind(kWayFlap, 0) != 0)
        {
            continue;
        }
        ModelPart part = from;
        Paint(part, m_look);
        part.shape = PartShape::Mesh;
        part.mesh.Clear();
        part.mesh.Append(PartMesh(from), to);
        part.position = glm::vec3(0.0f);
        part.rotation = glm::vec3(0.0f);
        part.size = glm::vec3(1.0f);
        piece.model.parts.push_back(std::move(part));
    }
    // It swings about its top edge, up and in, till its other edge is just under the roof over it (the skin's thickness under): out of
    // the way before anything comes down through there, and the last thing home.
    const glm::vec3 pivot = back * (hinge->position - ramp.hinge);
    const glm::vec3 arm = back * (edge->position - hinge->position);
    constexpr float kUnderRoof = 0.09f;
    const float length = glm::length(arm);
    const float swing = std::asin(std::clamp(-arm.y / length, 0.0f, 1.0f)) - std::asin(std::clamp(kUnderRoof / length, 0.0f, 1.0f));
    const glm::vec3 axis = glm::normalize(glm::cross(glm::vec3(arm.x, 0.0f, arm.z), glm::vec3(0.0f, 1.0f, 0.0f)));
    piece.at = [pivot, axis, swing](float open)
    {
        const glm::quat turn = glm::angleAxis(swing * Eased(open / 0.22f), axis);
        return CinePose{pivot - turn * pivot, turn};
    };
    return !piece.model.parts.empty();
}

void ShipMap::BuildRamps(Scene& scene, MeshLibrary& meshes)
{
    const ShipLayout* layout = LayoutOf(*g_kind);
    const size_t count = layout != nullptr ? layout->ramps.size() : 0;
    m_ramps.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        RampDoor& door = m_ramps[i];
        for (VehicleProp& prop : door.props)
        {
            prop.Clear(scene, nullptr);
        }
        door.props.clear();
        door.way = WayIn::Build(layout->ramps[i], RampGround(layout->ramps[i]), m_look.primary);
        if (WayIn::Piece flap; i == 0 && WayFlap(layout->ramps[i], flap))
        {
            door.way.pieces.push_back(std::move(flap));
        }
        for (size_t k = 0; k < door.way.lamps.size() && k < m_wayLamps.size() && m_lights != nullptr; ++k)
        {
            const CinePose home{kOrigin + layout->ramps[i].hinge, RampTurn(layout->ramps[i])};
            m_lights->Retune(m_wayLamps[k], home.Apply(door.way.lamps[k].at), home.rotation * door.way.lamps[k].direction, {0.86f, 0.93f, 1.0f}, 0.0f, 7.0f,
                             60.0f, 110.0f, 0);
            // (Nothing over the deck lit through it.)
            m_lights->Bound(m_wayLamps[k], kOrigin + glm::vec3(-40.0f, kFieldGround - 1.0f, -40.0f), kOrigin + glm::vec3(40.0f, -0.12f, 60.0f));
        }
        door.props.resize(door.way.pieces.size());
        for (size_t k = 0; k < door.props.size(); ++k)
        {
            VehicleProp& prop = door.props[k];
            prop.SetMerged(true);
            prop.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(door.way.pieces[k].model), {kOrigin + layout->ramps[i].hinge, RampTurn(layout->ramps[i])},
                       0, "ship_way" + std::to_string(i) + "_" + std::to_string(k) + "_");
            FarVisible(scene, prop);
            prop.SetLevel(scene); // (shut, it keeps the hall's light in and the yard's out)
        }
        door.shown = false;
    }
}

void ShipMap::ClearRamps(Scene& scene)
{
    for (RampDoor& door : m_ramps)
    {
        for (VehicleProp& prop : door.props)
        {
            prop.Clear(scene, nullptr);
        }
        for (const BodyHandle body : door.bodies)
        {
            m_physics->DestroyBody(body);
        }
    }
    m_ramps.clear();
}

void ShipMap::UpdateRamps(Scene& scene, float dt, bool blocked)
{
    const ShipLayout* layout = LayoutOf(*g_kind);
    if (layout == nullptr)
    {
        return;
    }
    // Down to the ground or up shut, every piece of it where WayIn has it by now; never up onto anybody -- somebody on it or under where
    // it swings sends it back down. Solid all the way (you, 2026-12-08: it was felt only shut and down, not while it swung).
    m_wayClock = std::fmod(m_wayClock + dt, 600.0f);
    for (size_t i = 0; i < m_ramps.size() && i < layout->ramps.size(); ++i)
    {
        RampDoor& door = m_ramps[i];
        const CinePose home{kOrigin + layout->ramps[i].hinge, RampTurn(layout->ramps[i])};
        const float before = door.down;
        const bool opening = m_hatchOpen || (blocked && door.down > 0.0f);
        door.down = std::clamp(door.down + (opening ? dt : -dt) / door.way.seconds, 0.0f, 1.0f);
        const bool moving = before != door.down;
        door.shutting = std::clamp(door.shutting + (opening ? -dt : dt) * 4.0f, 0.0f, 1.0f);
        for (size_t k = 0; k < door.way.lamps.size() && k < m_wayLamps.size() && m_lights != nullptr; ++k)
        {
            m_lights->SetIntensity(m_wayLamps[k], m_showingStage ? 0.0f : 11.0f * std::min(door.down * 10.0f, 1.0f));
        }
        for (const WayIn::Cue& cue : door.way.cues)
        {
            if (moving && (cue.open > before) != (cue.open > door.down))
            {
                m_wayCues.push_back(cue);
                m_wayCues.back().at = home.Apply(cue.at);
            }
        }
        // Moved by hand while it moves, and at rest part of the level (so feet are put on its treads, and it is metal underfoot).
        if (moving != door.moving)
        {
            door.moving = moving;
            for (const BodyHandle body : door.bodies)
            {
                m_physics->DestroyBody(body);
            }
            door.bodies.clear();
        }
        size_t body = 0;
        for (size_t k = 0; k < door.props.size(); ++k)
        {
            const WayIn::Piece& piece = door.way.pieces[k];
            VehicleProp& prop = door.props[k];
            const bool lit = !piece.lit || piece.lit(door.down, moving, m_wayClock);
            const bool hidden = m_showingStage || !lit;
            const CinePose at = piece.At(door.down, door.shutting);
            const CinePose world{home.Apply(at.position), home.rotation * at.rotation};
            if (moving || !door.shown || prop.Hidden() != hidden)
            {
                prop.SetHidden(scene, hidden);
                prop.Show(scene, world);
            }
            for (const WayIn::Solid& solid : piece.solids)
            {
                Transform stands;
                stands.position = world.Apply(solid.centre);
                stands.rotation = world.rotation * solid.turn;
                if (body >= door.bodies.size())
                {
                    door.bodies.push_back(m_physics->CreateBox(solid.half, stands, moving ? BodyMotion::Kinematic : BodyMotion::Static));
                    m_physics->SetOverlapGroup(door.bodies.back(), m_group);
                    m_physics->SetTag(door.bodies.back(), Surfaces::StepOfSet("deck_plate", true));
                }
                else if (moving)
                {
                    m_physics->SetTransform(door.bodies[body], stands); // (set, not driven: slow, and no speed left over once it stops)
                }
                ++body;
            }
        }
        door.shown = true;
    }
}

std::vector<WayIn::Cue> ShipMap::TakeWayCues()
{
    return std::exchange(m_wayCues, {});
}

void ShipMap::UpdateHatch(Scene& scene, MeshLibrary& meshes, float dt, bool blocked)
{
    if (!m_built)
    {
        return;
    }
    if (!g_kind->starter)
    {
        UpdateRamps(scene, dt, blocked);
        return;
    }
    // Sliding to where it is asked to be, over a second or so; solid only when it is all the way shut. Not shutting on anybody:
    // until it is all the way shut, somebody in the doorway sends it back open.
    const float before = m_hatchSlide;
    const bool opening = m_hatchOpen || (blocked && m_hatchSlide > 0.0f);
    m_hatchSlide = std::clamp(m_hatchSlide + (opening ? dt : -dt) / kHatchSeconds, 0.0f, 1.0f);
    const bool solid = m_hatchSlide <= 0.0f;
    if (!m_hatch.Built() || solid != m_hatchSolid)
    {
        m_hatch.Clear(scene, m_physics);
        m_hatch.Build(scene, meshes, solid ? m_physics : nullptr, std::make_shared<ModelAsset>(HatchModel()), Pose(glm::vec3(0.0f)), m_group,
                      "ship_hatch_");
        m_hatchSolid = solid;
        m_hatch.SetHidden(scene, m_showingStage);
        m_hatch.SetLevel(scene);
    }
    else if (before == m_hatchSlide)
    {
        return;
    }
    // Heard as it goes: the bolts, the panel on its runners, and home at either end.
    for (const WayIn::Cue& cue : {WayIn::Cue{0.02f, "World/breaker", {}, 0.7f, 0.9f}, WayIn::Cue{kHatchUnbolts, "World/door", {}, 0.9f, 0.8f},
                                  WayIn::Cue{0.93f, "World/crate_close", {}, 0.7f, 0.7f}})
    {
        if ((cue.open > before) != (cue.open > m_hatchSlide))
        {
            m_wayCues.push_back(cue);
            m_wayCues.back().at = kOrigin + glm::vec3(-kHalf, 1.2f, (KestrelStation::kAirlockFrom + KestrelStation::kAirlockTo) * 0.5f);
        }
    }
    // Eased, as a heavy thing on runners moves.
    const float eased = Eased((m_hatchSlide - kHatchUnbolts) / (1.0f - kHatchUnbolts));
    m_hatch.Show(scene, Pose(glm::vec3(0.0f, 0.0f, eased * (KestrelStation::kAirlockTo - KestrelStation::kAirlockFrom + 0.05f)), 0.0f), kHatchClip, m_hatchSlide);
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

const ShipKind* FindShipKind(const std::string& id)
{
    for (const ShipKind& kind : kShipKinds)
    {
        if (id == kind.id)
        {
            return &kind;
        }
    }
    return nullptr;
}

const ShipKind& ShipMap::Kind()
{
    return *g_kind;
}

const ShipLayout* ShipMap::Layout()
{
    return LayoutOf(*g_kind);
}

namespace
{
// The circuit a ship's lamps put away are on: never powered, so they give no light.
constexpr int kParkedCircuit = 9005;
constexpr size_t kLampPool[3] = {ShipMap::kCeilingLamps, 40, 8}; // ceiling, wall, flood (the biggest ship's rooms)
} // namespace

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
    m_meshLibrary = &meshes;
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
        // The lamps for its rooms, kept ready (whichever kind of ship it is puts them where it wants them: BuildKind).
        lights->SetPowered(kParkedCircuit, false);
        constexpr LightKind kKinds[3] = {LightKind::Ceiling, LightKind::Wall, LightKind::Flood};
        for (int k = 0; k < 3; ++k)
        {
            for (size_t i = 0; i < kLampPool[k]; ++i)
            {
                const int index = lights->Add(scene, meshes, kKinds[k], LightMood::Steady, kOrigin, {0.0f, -1.0f, 0.0f}, kParkedCircuit);
                lights->Park(scene, index, kParkedCircuit);
                m_lampPool[k].push_back(index);
            }
        }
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
        // And two under a later kind's belly, at its way in (BuildRamps puts them).
        for (int& lamp : m_wayLamps)
        {
            lamp = lights->AddLamp(kOrigin, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, 0);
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
    BuildKind(scene, meshes);
    m_built = true;
    PRED_LOG_INFO(Gameplay, "The ship ({}): {} bodies, {} entities", g_kind->registered, m_bodies.size(), m_entities.size());
}

void ShipMap::SetKind(Scene& scene, MeshLibrary& meshes, const std::string& id)
{
    const ShipKind* kind = FindShipKind(id);
    if (kind == nullptr)
    {
        PRED_LOG_WARN(Gameplay, "No kind of ship called {}: the {} kept", id, g_kind->id);
        return;
    }
    if (kind == g_kind)
    {
        return;
    }
    g_kind = kind;
    if (!m_built)
    {
        return;
    }
    ClearKind(scene);
    BuildKind(scene, meshes);
    PRED_LOG_INFO(Gameplay, "The ship is now the {} ({}): {} bodies, {} entities", g_kind->registered, g_kind->maker, m_bodies.size(), m_entities.size());
}

void ShipMap::ClearKind(Scene& scene)
{
    for (const Entity entity : m_entities)
    {
        scene.Destroy(entity);
    }
    m_entities.clear();
    for (const BodyHandle body : m_bodies)
    {
        m_physics->DestroyBody(body);
    }
    m_bodies.clear();
    if (m_meshLibrary != nullptr)
    {
        for (const MeshHandle mesh : m_meshes)
        {
            m_meshLibrary->Release(mesh);
        }
    }
    m_meshes.clear();
    ClearFittings(scene);
    m_hull.Clear(scene, nullptr);
    m_stageHull.Clear(scene, nullptr);
    m_hatch.Clear(scene, m_physics);
    m_hatchSolid = false;
    ClearRamps(scene);
    for (int which = 0; which < 2; ++which)
    {
        for (int leg = 0; leg < ShipLayout::kMaxLegs; ++leg)
        {
            m_struts[which][leg].Clear(scene, nullptr);
            m_pistons[which][leg].Clear(scene, nullptr);
            m_feet[which][leg].Clear(scene, nullptr);
            for (VehicleProp& door : m_podDoors[which][leg])
            {
                door.Clear(scene, nullptr);
            }
        }
        m_stairLanding[which].Clear(scene, m_physics);
        m_stairRamp[which].Clear(scene, m_physics);
        m_stairFlap[which].Clear(scene, nullptr);
        for (int side = 0; side < 2; ++side)
        {
            m_stairRails[which][side].Clear(scene, m_physics);
            m_stairPosts[which][side].Clear(scene, m_physics);
        }
    }
    m_stairSolid = false;
    if (m_lights != nullptr)
    {
        for (const std::vector<int>& pool : m_lampPool)
        {
            for (const int index : pool)
            {
                m_lights->Park(scene, index, kParkedCircuit);
            }
        }
    }
    m_bayFloods.clear();
    m_placements = {};
    m_ladders.clear();
}

void ShipMap::BuildKind(Scene& scene, MeshLibrary& meshes)
{
    PhysicsWorld& physics = *m_physics;
    const uint32_t group = m_group;
    const ShipLayout* layout = LayoutOf(*g_kind);
    {
        MapBuilder map(scene, meshes, &physics, "ship_");
        map.BeginBatching();
        map.Track(&m_entities, &m_bodies, &m_meshes);
        map.SetStructure(group);
        Builder b(map, physics, group, m_bodies);
        if (layout == nullptr)
        {
            BuildStructure(b);
            HatchFrame(b);
        }
        else
        {
            BuildLayout(b, *layout);
            BayDressing(b);
        }
    }
    BuildFittings(scene, meshes);
    const std::shared_ptr<const ModelAsset> fittings = ShipModel(g_kind->interiorModel);
    // Its outside, drawn round the rooms and never solid -- nobody is out there -- and the same again out on the stage.
    const auto hull = std::make_shared<ModelAsset>(HullModel(m_look));
    m_hull.Build(scene, meshes, nullptr, hull, Pose(glm::vec3(0.0f)), 0, "ship_hull_");
    m_stageHull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(HullModel(m_look, true)), {kStage, {1.0f, 0.0f, 0.0f, 0.0f}}, 0,
                      "ship_stage_");
    // A later kind's ramps, its way in (round the rooms: the stage's are part of its hull, shut).
    BuildRamps(scene, meshes);
    // Its landing gear and boarding stair, round the rooms and on the stage: put away until it stands on the ground.
    for (int which = 0; which < 2; ++which)
    {
        const std::string prefix = which == 0 ? "ship_" : "ship_stage_";
        for (int leg = 0; leg < LegCount(); ++leg)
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
        if (!g_kind->starter)
        {
            continue; // (no stair: its ramps)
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
    m_hullsFar = false;
    m_showSet = false;
    SetEngines(scene, m_burn);
    SetLift(scene, m_lift);

    // Its lamps, where its fittings' model has them (sockets lamp_ceiling_..., lamp_wall_..., lamp_flood_...): each lighting the room it
    // is in and no further, in this kind's light; the bay's floods kept, to light down through its floor doors while they hang open.
    m_bayFloods.clear();
    m_bayLitOpen = false;
    if (m_lights != nullptr)
    {
        size_t used[3] = {0, 0, 0};
        const std::vector<glm::vec4> plan = DeckPlan(0);
        for (const ModelSocket& socket : fittings->sockets)
        {
            const bool ceiling = socket.name.rfind("lamp_ceiling", 0) == 0;
            const bool wall = socket.name.rfind("lamp_wall", 0) == 0;
            const bool flood = socket.name.rfind("lamp_flood", 0) == 0;
            if (!ceiling && !wall && !flood)
            {
                continue;
            }
            const int k = flood ? 2 : wall ? 1 : 0;
            if (used[k] >= m_lampPool[k].size())
            {
                PRED_LOG_WARN(Gameplay, "The {} has more lamps than are kept ready: {} left dark", g_kind->registered, socket.name);
                continue;
            }
            const int index = m_lampPool[k][used[k]++];
            const glm::vec3 at = socket.position;
            glm::vec3 low;
            glm::vec3 high;
            if (layout != nullptr)
            {
                // Its room (the smallest round it), from its floor to its ceiling.
                const ShipLayout::Room* room = layout->RoomAt(at);
                low = room != nullptr ? room->min - glm::vec3(0.0f, 0.05f, 0.0f) : at - glm::vec3(3.0f);
                high = room != nullptr ? room->max : at + glm::vec3(3.0f);
            }
            else
            {
                glm::vec4 r{-kHalf, kNose, kHalf, kStern};
                float smallest = 1.0e9f;
                for (const glm::vec4& p : plan)
                {
                    const float area = (p.z - p.x) * (p.w - p.y);
                    if (at.x >= p.x && at.x <= p.z && at.z >= p.y && at.z <= p.w && area < smallest)
                    {
                        smallest = area;
                        r = p;
                    }
                }
                low = {r.x, -0.05f, r.y};
                high = {r.z, flood ? kBayTop : kTop, r.w};
            }
            const float range = flood ? 14.0f : wall ? 6.0f : 7.5f;
            m_lights->Refit(scene, index, kOrigin + at, {0.0f, -1.0f, 0.0f}, range, 0);
            m_lights->Bound(index, kOrigin + low, kOrigin + high);
            if (flood)
            {
                m_bayFloods.push_back(index);
            }
        }
        // A lamp in each lift's car (moved with it: PredationGame::UpdateLifts).
        m_liftLamps.clear();
        for (size_t i = 0; layout != nullptr && i < layout->shafts.size(); ++i)
        {
            m_liftLamps.push_back(used[0] < m_lampPool[0].size() ? m_lampPool[0][used[0]++] : -1);
            if (m_liftLamps.back() >= 0)
            {
                m_lights->Refit(scene, m_liftLamps.back(), kOrigin + layout->shafts[i].centre + glm::vec3(0.0f, 2.4f, 0.0f), {0.0f, -1.0f, 0.0f}, 4.0f, 0);
            }
        }
    }
    // Its lifts (Lifts builds their cars and doors, as a site's): stopping at every deck their shafts pass, always powered.
    m_lifts.clear();
    for (size_t i = 0; layout != nullptr && i < layout->shafts.size(); ++i)
    {
        const ShipLayout::Shaft& shaft = layout->shafts[i];
        FacilityMap::Lift lift;
        lift.centre = kOrigin + shaft.centre;
        lift.out = shaft.out;
        for (int deck = shaft.low; deck <= shaft.high; ++deck)
        {
            lift.stops.push_back(kOrigin.y + ShipLayout::DeckFloor(deck));
        }
        lift.lowest = shaft.low;
        lift.ground = 0;
        lift.building = -1;
        lift.lamp = i < m_liftLamps.size() ? m_liftLamps[i] : -1;
        m_lifts.push_back(lift);
    }

    // What WorldObjects puts aboard: a locker in the loadout room, against the hull, its door to the room (you, 2026-12-07: one, clear
    // of everything) -- and the ammunition by its bench (a later kind's where its model has them: locker, ammo_0, ammo_1).
    // The kit is drawn at the loadout locker.
    if (layout == nullptr)
    {
        m_placements.lockers.push_back({ToWorld({kHalf - 0.47f, kDeck, 0.75f}), glm::radians(90.0f)});
        m_placements.ammoCrates.push_back({ToWorld({1.28f, kDeck, -2.45f}), glm::radians(-90.0f)});
        m_placements.ammoCrates.push_back({ToWorld({1.28f, kDeck, 0.35f}), glm::radians(-90.0f)});
    }
    else
    {
        for (const ModelSocket& socket : fittings->sockets)
        {
            // (Which way it faces out: the socket's front, its -z.)
            const glm::vec3 front = socket.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f);
            const float yaw = std::atan2(-front.x, -front.z);
            if (socket.name == "locker")
            {
                m_placements.lockers.push_back({kOrigin + socket.position, yaw});
            }
            else if (socket.name.rfind("ammo_", 0) == 0)
            {
                m_placements.ammoCrates.push_back({kOrigin + socket.position, yaw});
            }
        }
        for (Ladder ladder : layout->ladders)
        {
            ladder.foot += kOrigin;
            m_ladders.push_back(ladder);
        }
    }
}

void ShipMap::SetLook(Scene& scene, MeshLibrary& meshes, const ShipHullLook& look)
{
    if (look == m_look && m_hull.Built())
    {
        return;
    }
    const bool refit = look.modules != m_look.modules;
    m_look = look;
    if (!m_built)
    {
        return;
    }
    if (refit)
    {
        BuildFittings(scene, meshes);
    }
    // Both outsides made again for it, where they are now.
    const CinePose home = m_hull.Home();
    const CinePose stage = m_stageHull.Home();
    const auto hull = std::make_shared<ModelAsset>(HullModel(m_look));
    m_hull.Clear(scene, nullptr);
    m_stageHull.Clear(scene, nullptr);
    m_hull.Build(scene, meshes, nullptr, hull, home, 0, "ship_hull_");
    m_stageHull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(HullModel(m_look, true)), stage, 0, "ship_stage_");
    // And the stair's flaps (or a later kind's ramps), in the paint.
    BuildRamps(scene, meshes);
    for (int which = 0; which < 2 && g_kind->starter; ++which)
    {
        m_stairFlap[which].Clear(scene, nullptr);
        m_stairFlap[which].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairFlapModel(m_look.primary)), Pose(glm::vec3(0.0f)), 0,
                                 which == 0 ? "ship_stair_flap_" : "ship_stage_stair_flap_");
        FarVisible(scene, m_stairFlap[which]);
    }
    m_hullsFar = false;
    m_showSet = false;
    SetEngines(scene, m_burn);
    SetLift(scene, m_lift);
}

namespace
{

// The boarding stair (its height and slot: kStairTop): the landing's outer edge (where the ramp hangs from it) and its inner
// end (a little way into the slot, held in it), how far down to the ground the ramp reaches and how far out, and how far in
// it slides when it is put away -- the ramp's end in past the slot's flap.
constexpr float kStairEdge = -5.3f;
constexpr float kStairInner = kPortSkin + 0.22f;
constexpr float kStairRun = 3.8f;
const float kStairDrop = kStairTop - (kFieldGround + 0.12f + 0.085f); // (its deck a hand off the pad, on its feet: they were in the ground)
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
    // (A later kind's where its model has them.)
    const ShipLayout* layout = LayoutOf(*g_kind);
    const int last = std::max(LegCount() - 1, 0);
    const glm::vec2 at = layout != nullptr ? (layout->legs.empty() ? glm::vec2(0.0f) : layout->legs[static_cast<size_t>(std::clamp(leg, 0, last))])
                                           : kLegs[std::clamp(leg, 0, 3)];
    return {at.x, kLegTop, at.y};
}

int ShipMap::LegCount()
{
    const ShipLayout* layout = LayoutOf(*g_kind);
    return layout != nullptr ? std::min(static_cast<int>(layout->legs.size()), ShipLayout::kMaxLegs) : 4;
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
    Stout(model);
    return model;
}

ModelAsset ShipMap::GearPistonModel()
{
    // The piston: polished, its end at the origin and the rest of it up inside the strut.
    ModelAsset model;
    model.name = "gear_piston";
    HullCylinder(model, "piston", {0.0f, kPiston * 0.5f + 0.02f, 0.0f}, 0.16f, kPiston + 0.04f, {0.0f, 0.0f, 0.0f}, {0.7f, 0.71f, 0.72f}, 0.95f);
    Stout(model);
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
    Stout(model);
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
    Stout(model);
    return model;
}

namespace
{

// Where along the pod its middle is, from the hinge: the way the leg folds (the forward half of them forward).
float PodMiddle(int leg)
{
    const float way = leg < ShipMap::LegCount() / 2 ? -1.0f : 1.0f;
    return way * (kPodLength * 0.5f - kPodBehind) * GearScale();
}

} // namespace

void ShipMap::GearHousings(ModelAsset& hull)
{
    const glm::vec3 shell{0.24f, 0.25f, 0.27f};
    const glm::vec3 lining{0.07f, 0.075f, 0.08f};
    const float bottom = kBelly - kPodDepth;
    const float podHalf = kPodHalf * GearScale();
    const float podLength = kPodLength * GearScale();
    for (int leg = 0; leg < LegCount(); ++leg)
    {
        const glm::vec3 hinge = GearHinge(leg);
        const float mid = hinge.z + PodMiddle(leg);
        const float z0 = mid - podLength * 0.5f;
        const float z1 = mid + podLength * 0.5f;
        const std::string n = "gear_pod" + std::to_string(leg);
        // Its sides and ends, open underneath where its doors are; dark inside.
        HullBox(hull, n + "_side_a", {hinge.x - podHalf - 0.07f, bottom, z0 - 0.07f}, {hinge.x - podHalf, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_side_b", {hinge.x + podHalf, bottom, z0 - 0.07f}, {hinge.x + podHalf + 0.07f, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_end_a", {hinge.x - podHalf, bottom, z0 - 0.07f}, {hinge.x + podHalf, kBelly + 0.02f, z0}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_end_b", {hinge.x - podHalf, bottom, z1}, {hinge.x + podHalf, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_lining", {hinge.x - podHalf, kBelly - 0.02f, z0}, {hinge.x + podHalf, kBelly + 0.01f, z1}, lining);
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
    // A few broad grip strips set into the deck (14 thin ones shimmered into a striped band seen from the door).
    const int treads = 8;
    for (int i = 0; i < treads; ++i)
    {
        const float x = foot + 0.3f + (kStairLength - 0.5f) * (static_cast<float>(i) + 0.5f) / static_cast<float>(treads);
        HullBox(model, "fx_stair_tread", {x - 0.08f, kStairTop - 0.01f, kStairFrom + 0.12f}, {x + 0.08f, kStairTop + 0.012f, kStairTo - 0.12f},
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

CinePose ShipMap::StairRampPose(float down)
{
    const glm::quat tilt = glm::angleAxis(down * kStairSlope, glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::vec3 hinge{kStairEdge, kStairTop, 0.0f};
    return {hinge - tilt * hinge, tilt};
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
        m_gearRising[which] = std::clamp(m_gearRising[which] + (m_gearWanted[which] ? -dt : dt) * 4.0f, 0.0f, 1.0f);
        m_gearDown[which] = std::clamp(m_gearDown[which] + (m_gearWanted[which] ? dt : -dt) / kGearSeconds, 0.0f, 1.0f);
        m_stairOut[which] = std::clamp(m_stairOut[which] + (m_stairWanted[which] ? dt : -dt) / stairSeconds, 0.0f, 1.0f);
    }
    m_fittingsSet = true;
    // Round the rooms the stair is walked on: solid all the way out, and only then.
    const bool solid = m_stairOut[0] >= 1.0f;
    if (g_kind->starter && solid != m_stairSolid)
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
    const float settle = t > 0.9f ? 0.025f * std::sin((t - 0.9f) / 0.1f * 3.14159265f) * (1.0f - m_gearRising[which]) : 0.0f;
    const float extension = run * kPiston + settle;
    const bool stowed = t <= 0.0f;
    const float podHalf = kPodHalf * GearScale();
    for (int leg = 0; leg < LegCount(); ++leg)
    {
        const glm::vec3 hinge = GearHinge(leg);
        const glm::quat swing = glm::angleAxis(leg < LegCount() / 2 ? fold : -fold, glm::vec3(1.0f, 0.0f, 0.0f));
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
            const float edge = side == 0 ? -podHalf : podHalf;
            const glm::vec3 at = glm::vec3(hinge.x + edge, kBelly - kPodDepth, hinge.z + mid);
            m_podDoors[which][leg][side].SetHidden(scene, hidden);
            m_podDoors[which][leg][side].Show(scene, place(at, glm::angleAxis(side == 0 ? -doors : doors, glm::vec3(0.0f, 0.0f, 1.0f))));
        }
    }
    // The stair, coming out: the flap over its slot under the door swinging down flat against the side, the stair sliding
    // straight out of the slot at the height it stands (never up or down), its rails standing up, then the ramp swinging down
    // from level to the ground. Put away it goes the other way -- the ramp up level, the rails folded flat across it, slid in
    // under the floor and the flap shut over it -- and, all the way in, only the flap is drawn.
    if (!g_kind->starter)
    {
        return; // (a later kind has no stair: its ramps are its way in)
    }
    const float out = m_stairOut[which];
    const float flap = Eased(out / 0.13f) * 3.14159265f;
    const float slide = (1.0f - Eased((out - 0.11f) / 0.41f)) * kStairSlide;
    const float folded = 1.0f - Eased((out - 0.52f) / 0.16f);
    const CinePose swung = StairRampPose(Eased((out - 0.68f) / 0.32f));
    const glm::vec3 hatch{0.0f};
    const glm::vec3 shift = hatch + glm::vec3(slide, 0.0f, 0.0f);
    const bool away = out <= 0.0f;
    m_stairFlap[which].SetHidden(scene, hidden);
    m_stairFlap[which].Show(scene, place(hatch + glm::vec3(kPortSkin, kStairSlotLow, 0.0f), glm::angleAxis(flap, glm::vec3(0.0f, 0.0f, 1.0f))));
    m_stairLanding[which].SetHidden(scene, hidden || away);
    m_stairRamp[which].SetHidden(scene, hidden || away);
    m_stairLanding[which].Show(scene, place(shift, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
    const glm::quat tilt = swung.rotation;
    const glm::vec3 rampAt = shift + swung.position;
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
    if (const ShipLayout* layout = LayoutOf(*g_kind))
    {
        return layout->Plan(deck);
    }
    if (deck != 0)
    {
        return {};
    }
    // The cockpit (into the nose), the ops room, the corridor, the bunks and the galley, the loadout room, the bay, the engine
    // room.
    return {{-kHalf, kNoseFloor, kHalf, kOpsFront},
            {-kHalf, kOpsFront, kHalf, kCrewFront},
            {-kCorridor, kCrewFront, kCorridor, kBayFront},
            {-kHalf, kCrewFront, -kCorridor, kBunksBack},
            {-kHalf, kBunksBack, -kCorridor, kBayFront},
            {kCorridor, kCrewFront, kHalf, kBayFront},
            {-kBayHalf, kBayFront, kBayHalf, kBayBack},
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

CinePose ShipMap::Fitting(const std::string& name)
{
    // Where the fittings' model has it (an empty of that name, in the ship's frame), in the world.
    for (const ModelSocket& socket : ShipModel(g_kind->interiorModel)->sockets)
    {
        if (socket.name == name)
        {
            return {kOrigin + socket.position, socket.Rotation()};
        }
    }
    PRED_LOG_ERROR(Gameplay, "The ship's fittings have no {}", name);
    return Pose(glm::vec3(0.0f));
}

glm::vec3 ShipMap::Spawn(uint8_t player) const
{
    // In the meeting room, behind the chairs, looking at the screens.
    return Fitting("spawn_" + std::to_string(player % 8)).position;
}

float ShipMap::SpawnYaw() const
{
    // Facing the briefing screens from where the crew stand: forward in the Promise, but each later ship has them its own way.
    glm::vec3 spots{0.0f};
    for (uint8_t player = 0; player < 8; ++player)
    {
        spots += Spawn(player) / 8.0f;
    }
    const glm::vec3 faces = (Fitting("briefing_screen_0").position + Fitting("briefing_screen_1").position) * 0.5f - spots;
    return std::atan2(faces.x, -faces.z);
}

CinePose ShipMap::LoadoutLocker() const
{
    // The middle of its screen, on its face, turned to look out into the loadout room (-x), across from the room's door.
    return Fitting("loadout_screen");
}

CinePose ShipMap::SuitLocker() const
{
    return Fitting("suit_locker");
}

bool ShipMap::Aboard(const glm::vec3& point)
{
    const glm::vec3 local = point - kOrigin;
    if (const ShipLayout* layout = LayoutOf(*g_kind))
    {
        return layout->Inside(local);
    }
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
    if (const ShipLayout* layout = LayoutOf(*g_kind))
    {
        // Over a ramp's hole, or anywhere under where it swings down to the ground.
        for (const ShipLayout::Ramp& ramp : layout->ramps)
        {
            const glm::vec3 across{ramp.down.z, 0.0f, -ramp.down.x};
            const glm::vec3 from = local - ramp.hinge;
            const float along = glm::dot(from, ramp.down);
            const float side = std::abs(glm::dot(from, across));
            if (along > -0.4f && along < ramp.length + 0.5f && side < ramp.width * 0.5f + 0.3f && local.y > kFieldGround - 0.2f && local.y < kDoorTop)
            {
                return true;
            }
        }
        return false;
    }
    return local.y > -0.6f && local.y < kDoorTop && local.x > -kHalf - kWallT - 0.5f && local.x < -kHalf + 0.5f &&
           local.z > KestrelStation::kAirlockFrom - 0.35f && local.z < KestrelStation::kAirlockTo + 0.35f;
}

CinePose ShipMap::HatchControl(int which) const
{
    // Inside: on the wall aft of the hatch, at hand height, facing into the ops room. Outside: on the hull just aft of it, facing out.
    return Fitting("hatch_control_" + std::to_string(std::clamp(which, 0, kHatchControls - 1)));
}

Entity ShipMap::HatchControlPart(int which, const char* name) const
{
    return m_hatchControls[std::clamp(which, 0, kHatchControls - 1)].Part(name);
}

bool ShipMap::WayInMoving() const
{
    if (g_kind->starter)
    {
        return m_hatchSlide > 0.0f && m_hatchSlide < 1.0f;
    }
    return std::any_of(m_ramps.begin(), m_ramps.end(), [](const RampDoor& door) { return door.moving; });
}

glm::vec3 ShipMap::WayOut() const
{
    // (A fitting faces along its +z, as it stands in the game: its Blender empty's yaw turned into the game's frame.)
    const glm::vec3 faces = HatchControl(1).rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    return glm::normalize(glm::vec3(faces.x, 0.0f, faces.z) + glm::vec3(1e-6f, 0.0f, 0.0f));
}

CinePose ShipMap::Helm() const
{
    return Fitting("helm");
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
    // Each where the fittings have it, at its own size (you, 2026-12-07: only what is true and wanted on them): either side of the
    // helm's course screen, lying in the console and tipped up to the seats, where the ship is and where it is going to port, its
    // contracts to starboard; the airlock's on the chamber's face to the ops room, over the inner door's control; the bay's beside
    // its forward pressure door, where whoever is going to the shuttle passes it.
    // And the navigation table's top, lying flat, its top edge away from whoever stands at it.
    CinePose chart = BriefingConsole();
    chart.position += glm::vec3(0.0f, 1.068f, 0.0f);
    chart.rotation = chart.rotation * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    return {{PanelPage::Chart, chart, {1.04f, 0.46f}},
            {PanelPage::Navigation, Fitting("panel_nav"), {0.82f, 0.46f}},
            {PanelPage::Comms, Fitting("panel_comms"), {0.82f, 0.46f}},
            {PanelPage::Bay, Fitting("panel_bay"), {1.2f, 0.72f}}};
}

CinePose ShipMap::BriefingConsole() const
{
    // The navigation table behind the pilots' seats, its front aft, towards where people come in and stand.
    return Fitting("console");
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
    return Fitting("terminal_screen");
}

CinePose ShipMap::BriefingScreen(int index, float& width) const
{
    width = kScreenWidth;
    return Fitting(index == 0 ? "briefing_screen_0" : "briefing_screen_1");
}

void ShipMap::ShowFor(Scene& scene, const glm::vec3& eye, bool title)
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
    if (m_showSet && stage == m_showingStage && title == m_showingTitle)
    {
        return;
    }
    m_showSet = true;
    m_showingStage = stage;
    m_showingTitle = title;
    // Looking at the stage: its ship, and nothing of the one everybody is standing in -- rooms, bay, shuttle and all. (Its gear and
    // stair go with its hull: ShowFittings.)
    m_stageHull.SetHidden(scene, !stage || title);
    m_hull.SetHidden(scene, stage);
    if (m_field.Built())
    {
        m_field.SetHidden(scene, !m_fieldShown || (stage && !m_stageAtShip));
        m_fieldDressing.SetHidden(scene, !m_fieldShown || (stage && !m_stageAtShip));
    }
    if (m_hatch.Built())
    {
        m_hatch.SetHidden(scene, stage);
    }
    for (RampDoor& door : m_ramps)
    {
        door.shown = false; // (each piece put away or shown again by UpdateRamps, its lights with it)
        for (VehicleProp& prop : door.props)
        {
            prop.SetHidden(scene, true);
        }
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
    m_fittings.SetHidden(scene, stage);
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
    // (Nothing streaming past and nothing to put away: most frames, and all of them on the ground.)
    if (speed <= 0.0f && !m_dustShown)
    {
        return;
    }
    // Round the ship, never inside it: its outside's box, and a little more, is kept clear. Measured once for each hull -- it was every
    // corner of her looked at every frame, under way or not (you, 2026-12-14).
    if (m_hull.Built() && m_dustHullOf != m_hull.Model())
    {
        m_dustHullOf = m_hull.Model();
        bool any = false;
        for (const ModelPart& part : m_dustHullOf->parts)
        {
            glm::vec3 lo = part.position - part.size * 0.5f;
            glm::vec3 hi = part.position + part.size * 0.5f;
            if (part.shape == PartShape::Mesh)
            {
                if (part.mesh.vertices.empty())
                {
                    continue;
                }
                const AABB bounds = part.mesh.ComputeBounds();
                lo = part.position + bounds.min;
                hi = part.position + bounds.max;
            }
            m_dustHull.min = any ? glm::min(m_dustHull.min, lo) : lo;
            m_dustHull.max = any ? glm::max(m_dustHull.max, hi) : hi;
            any = true;
        }
    }
    const AABB& hull = m_dustHull;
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

namespace
{

// Lights the hull's parts named `prefix` (named so by the model: Assets/Models/Source/Ships) by how hard they burn.
void Glow(Scene& scene, VehicleProp& hull, const char* prefix, float burn)
{
    if (!hull.Built())
    {
        return;
    }
    for (const ModelPart& part : hull.Model()->parts)
    {
        if (part.name.rfind(prefix, 0) == 0)
        {
            if (MeshRenderer* renderer = scene.GetMeshRenderer(hull.Part(part.name)))
            {
                renderer->material.emissive = part.color * (part.emissive + burn * 7.0f);
            }
        }
    }
}

} // namespace

void ShipMap::SetEngines(Scene& scene, float burn)
{
    m_burn = std::clamp(burn, 0.0f, 1.0f);
    Glow(scene, m_hull, "fx_engine_glow", m_burn);
    Glow(scene, m_stageHull, "fx_engine_glow", m_burn);
}

void ShipMap::SetLift(Scene& scene, float lift)
{
    m_lift = std::clamp(lift, 0.0f, 1.0f);
    Glow(scene, m_hull, "fx_lift_glow", m_lift);
    Glow(scene, m_stageHull, "fx_lift_glow", m_lift);
}

void ShipMap::Anchors(std::map<std::string, CinePose>& anchors) const
{
    if (!m_built)
    {
        return;
    }
    anchors["ship"] = Pose(glm::vec3(0.0f));
    anchors["hangar"] = Fitting("anchor_hangar");
    anchors["ship_shuttle_home"] = m_shuttle.Home();
    anchors["cockpit"] = Fitting("anchor_cockpit");
    anchors["briefing"] = Fitting("anchor_briefing");
    anchors["engines"] = g_kind->starter ? Pose({0.0f, 1.3f, kStern + 6.0f}) : Fitting("anchor_engines");
    anchors["stage"] = {m_stageAtShip ? kOrigin : kStage, {1.0f, 0.0f, 0.0f, 0.0f}};
}

} // namespace pred
