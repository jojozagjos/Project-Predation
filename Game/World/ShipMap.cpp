#include "Game/World/ShipMap.h"
#include "Game/World/HullPattern.h"

#include "Engine/Core/Loading.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/Exhaust.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/LevelLights.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/Outpost.h"
#include "Game/World/ScreenHousing.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/ShipPanels.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <utility>
#include <vector>

namespace pred
{
namespace
{
using namespace ShipSpec;

// The dust past the windows under way
const glm::vec3 kDustColour{0.75f, 0.82f, 1.0f};
constexpr float kDustGlow = 7.0f;
constexpr float kDustLength = 9.0f;

// Worn industrial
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
const Material kPanelUpper = Material::Diffuse({0.40f, 0.42f, 0.41f}, 0.72f);
const Material kPanelLower = Material::Diffuse({0.17f, 0.19f, 0.20f}, 0.75f);
const Material kHullDark = Material::Metal({0.17f, 0.18f, 0.19f}, 0.55f);

Material Glow(const glm::vec3& colour, float strength)
{
    Material material = Material::Diffuse(colour, 0.4f);
    material.emissive = colour * strength;
    return material;
}

const Material kIndicator = Glow({0.2f, 0.9f, 0.4f}, 2.0f);
const Material kReactorGlow = Glow({0.35f, 0.6f, 1.0f}, 1.6f);

// Where the ship being built has her own frame's middle (AsAt)
glm::vec3 g_origin = kOrigin;

// The ship's frame to the world's
Transform At(const glm::vec3& local, float yawDegrees = 0.0f)
{
    Transform transform;
    transform.position = g_origin + local;
    transform.rotation = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    return transform;
}

CinePose Pose(const glm::vec3& local, float yawDegrees = 0.0f)
{
    return {g_origin + local, TurnFromDegrees({0.0f, yawDegrees, 0.0f})};
}

// A gap in a wall
struct Opening
{
    float from = 0.0f;
    float to = 0.0f;
    float bottom = 0.0f;
    float top = 0.0f;
};

const Material& Surfaced(const Material& material)
{
    struct Made
    {
        const Material* plain;
        const char* surface;
        float metres;
        float keep;
    };
    static const Made kMade[] = {
        {&kWall, "ship_panel", 5.0f, 0.1f},       {&kWallDark, "ship_panel", 5.0f, 0.1f},       {&kCeiling, "ship_panel", 5.0f, 0.1f},
        {&kBayWall, "bay_panel", 5.0f, 0.1f},       {&kFrame, "helmet_composite", 0.8f, 0.0f},          {&kRib, "helmet_composite", 0.8f, 0.0f},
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

// Within the ship, where no weather lies
Material Laid(const Material& material)
{
    Material laid = Surfaced(material);
    laid.weathering = 0.0f;
    return laid;
}

// Everything the ship is built of, in its own frame, into one structure
class Builder
{
public:
    explicit Builder(MapBuilder& map) : m_map(map) {}

    // Solid and drawn, between two corners
    void Solid(const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material)
    {
        m_map.AddBox(name, At((lo + hi) * 0.5f), glm::abs(hi - lo), Laid(material));
    }
    // Drawn only
    void Shape(const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material)
    {
        m_map.AddMesh(name, At((lo + hi) * 0.5f), Primitives::Box(glm::abs(hi - lo)), Laid(material), false);
    }
    // Drawn only, and casting no shadow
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
    // A flight of stairs, solid as it is shaped
    void Stairs(const char* name, const ShipLayout::Flight& flight, const Material& material)
    {
        const Transform transform = At(flight.foot, glm::degrees(flight.yaw));
        const float steps = static_cast<float>(flight.steps);
        const float rise = flight.rise / steps;
        const float run = flight.run / steps;
        m_map.AddMesh(name, transform, Primitives::Stairs(flight.steps, flight.width, rise, run), Laid(kWallDark), true);
        const auto put = [&](const char* piece, const glm::vec3& centre, const glm::vec3& size, const glm::quat& turn, const Material& of)
        {
            Transform at = transform;
            at.position += transform.rotation * centre;
            at.rotation = transform.rotation * turn;
            m_map.AddMesh(piece, at, Primitives::Box(size), Laid(of), false);
        };
        const glm::quat level(1.0f, 0.0f, 0.0f, 0.0f);
        const float slope = std::atan2(rise, run);
        const glm::quat up = glm::angleAxis(-slope, glm::vec3(1.0f, 0.0f, 0.0f));
        for (int i = 0; i < flight.steps; ++i)
        {
            const float top = rise * static_cast<float>(i + 1);
            const float front = run * static_cast<float>(i);
            put("ship_stair_tread", {0.0f, top - 0.008f, front + run * 0.5f - 0.011f}, {flight.width + 0.02f, 0.024f, run + 0.028f}, level, material);
            put("ship_stair_nosing", {0.0f, top - 0.008f, front - 0.01f}, {flight.width + 0.024f, 0.028f, 0.035f}, level, kHazardYellow);
        }
        // A rail either side, up from the first step to the last
        constexpr float kRail = 0.92f;
        const float length = std::hypot(flight.rise - rise, flight.run - run);
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = side * (flight.width * 0.5f - 0.035f);
            const glm::vec3 middle{x, (flight.rise + rise) * 0.5f + kRail, flight.run * 0.5f};
            put("ship_stair_rail", middle, {0.04f, 0.04f, length + 0.1f}, up, kPipe);
            for (int i = 0; i < flight.steps; i += 4)
            {
                const float top = rise * static_cast<float>(i + 1);
                put("ship_stair_post", {x, top + kRail * 0.5f, run * (static_cast<float>(i) + 0.5f)}, {0.03f, kRail, 0.03f}, level, kPipe);
            }
        }
    }
    // The rooms' panels, over the walls put up so far
    void Panels(ShipPanels::Plan plan, const ModelAsset* fittings)
    {
        plan.walls = m_walls;
        static const Material* const kOf[ShipPanels::kKinds] = {&kRib, &kPanelLower, &kPanelUpper, &kFrame, &kRib};
        const std::vector<ShipPanels::Piece> pieces = LoadingAside([&] { return ShipPanels::Lay(plan, fittings); });
        m_map.SetShadows(false);
        for (const ShipPanels::Piece& piece : pieces)
        {
            m_map.AddMesh("ship_panels", At(glm::vec3(0.0f)), piece.mesh, Laid(*kOf[static_cast<size_t>(piece.kind)]), false);
        }
        m_map.SetShadows(true);
    }
    // A piece of a wall, let into the deck it stands on, a kick strip along its foot
    void WallPiece(const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material)
    {
        m_walls.push_back({lo, hi});
        const bool stands = std::abs(lo.y) < 0.01f || std::abs(lo.y - ShipLayout::kDeckStep) < 0.01f;
        Solid(name, stands ? lo - glm::vec3(0.0f, 0.08f, 0.0f) : lo, hi, material);
        if (stands && hi.y - lo.y > 0.3f)
        {
            const glm::vec3 proud = hi.x - lo.x < hi.z - lo.z ? glm::vec3(0.014f, 0.0f, 0.012f) : glm::vec3(0.012f, 0.0f, 0.014f);
            Shape("ship_wall_foot", lo - proud, glm::vec3(hi.x, lo.y + 0.11f, hi.z) + proud, kFrame);
        }
    }
    // Solid only
    void Barrier(const glm::vec3& lo, const glm::vec3& hi)
    {
        // Glass, or the hull from outside
        m_map.AddSolid(At((lo + hi) * 0.5f), glm::abs(hi - lo), Surfaces::StepOfSet("", true));
    }

    // A wall running across the ship (along x) between z0 and z1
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
            WallPiece(name, low, high, material);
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
    std::vector<ShipPanels::Box> m_walls;
};

// The layout, in the ship's frame
constexpr float kTop = 2.7f;      // the crew sections' ceilings
constexpr float kRoof = 3.0f;     // and the top of the roof over them
constexpr float kBayTop = 5.6f;   // the bay's ceiling
constexpr float kBayRoof = 5.95f;
constexpr float kSlab = 0.5f;     // the floor's thickness, under y = 0
constexpr float kWallT = 0.25f;
constexpr float kDoorTop = 2.2f;
constexpr float kDoorHalf = 0.7f;
constexpr float kHalf = 3.4f;
// The ammunition box on the first ship's gear bench
constexpr glm::vec3 kBenchAmmo{2.4f, 0.92f, -3.36f};
constexpr float kBayHalf = 5.4f;  // the bay
constexpr float kNose = -17.0f;
constexpr float kNoseFloor = -19.05f;
constexpr float kOpsFront = -11.5f;  // cockpit | ops room
constexpr float kCrewFront = -4.0f;  // ops room | crew section
constexpr float kBayFront = 3.5f;    // crew section | bay
constexpr float kBayBack = 22.0f;    // bay | engine room
constexpr float kStern = 27.0f;      // the engine room's back wall
// The corridor down the crew section, between the bunks and the loadout room
constexpr float kCorridor = 0.8f;
constexpr float kPartition = 0.1f;
// The rooms either side of the corridor
constexpr float kBunksBack = 0.45f;
constexpr Opening kBunksDoor{-1.6f, -0.4f, 0.0f, kDoorTop};
constexpr Opening kGalleyDoor{0.9f, 1.9f, 0.0f, kDoorTop};
constexpr Opening kGearDoor{-1.6f, -0.4f, 0.0f, kDoorTop};
// The portholes in the port side
constexpr Opening kPortholes[] = {{-2.75f, -2.25f, 1.35f, 1.85f}, {1.55f, 2.05f, 1.35f, 1.85f}};
// The bay doors in the bay's floor
constexpr float kDoorsHalfX = 4.5f;
constexpr float kDoorsFront = 4.5f;
constexpr float kDoorsBack = 18.5f;
// The boarding stair, which slides straight out of a slot in the port side under the door
constexpr float kStairTop = -0.2f;
constexpr float kStairWide = 0.25f;
constexpr float kStairPivot = 0.06f;
constexpr float kStairSlotLow = kStairTop - 0.3f;
constexpr float kStairSlotTop = kStairTop + 0.11f;
constexpr float kStairSlotFrom = KestrelStation::kAirlockFrom - kStairWide - 0.12f;
constexpr float kStairSlotTo = KestrelStation::kAirlockTo + kStairWide + 0.12f;
// The port side's skin there (the body's side, HullModel), which the flap sits in
constexpr float kPortSkin = -(kHalf + kWallT + 0.25f);
// The circuit the outpost's lamps are on, round the rooms
constexpr int kFieldCircuit = 9001;
constexpr int kRoomCircuits = 5000; // and up: an outpost's rooms (OutpostInteriors)
constexpr int kSpareFieldCircuit = 9003;
constexpr size_t kFieldLamps = Outpost::kMaxLamps;
// What is planted at an outpost
const glm::vec3 kOutpostGreen{0.20f, 0.29f, 0.12f};
// The cockpit's side windows
constexpr Opening kSideWindow{-16.3f, -13.0f, 1.0f, 2.1f};
// The briefing screen

void BayDressing(Builder& b);
void HatchFrame(Builder& b);
float Eased(float t);

// The other side of one of the bay's walls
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
    const Material deck = Surfaces::Apply(kDeckPlate, "deck_plate", 1.6f, 0.6f);
    const Material bayDeck = Surfaces::Apply(kBayDeck, "deck_plate", 1.6f, 0.6f);
    // The cockpit's floor on into the nose is the fittings' model's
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
    // What anybody up on top stands on
    {
        const float skin = 0.06f;
        const float body = outer + 0.25f - 0.5f;
        const float bay = bayOuter + 0.3f - 0.4f;
        const float bayFront = kBayFront - kWallT - skin;
        const float bayBack = kBayBack + kWallT + skin;
        b.Barrier({-body, kRoof, kNose}, {body, kRoof + 0.33f, 0.6f});
        // Over the galley the roof rises into the bay's fairing
        b.Barrier({-body, kRoof, 0.6f}, {body, kRoof + 0.85f, 1.4f});
        b.Barrier({-body, kRoof, 1.4f}, {body, kRoof + 1.4f, bayFront});
        b.Barrier({-bay, kBayRoof, bayFront}, {bay, kBayRoof + 0.23f, bayBack});
        b.Barrier({-body, kRoof, bayBack}, {body, kRoof + 0.33f, kStern + kWallT + skin + 0.1f});
    }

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
        // To port, the boarding door, out of the ops room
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
    // The side windows' frames
    for (const float x : {-outer, kHalf})
    {
        b.Shape("ship_mullion", {x, kSideWindow.bottom, -14.7f}, {x + kWallT, kSideWindow.top, -14.6f}, kFrame);
    }

    // Bulkheads between the sections, a door through each in the middle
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
    // The pressure doors' frames on both faces of their bulkheads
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

    // The crew section
    b.WallZ("ship_partition", kCrewFront + kWallT * 0.5f, kBayFront - kWallT, -kCorridor - kPartition, -kCorridor, 0.0f, kTop, {kBunksDoor, kGalleyDoor}, kWall);
    b.WallZ("ship_partition", kCrewFront + kWallT * 0.5f, kBayFront - kWallT, kCorridor, kCorridor + kPartition, 0.0f, kTop, {kGearDoor}, kWall);
    b.WallX("ship_partition", -kHalf, -kCorridor - kPartition, kBunksBack, kBunksBack + kPartition, 0.0f, kTop, {}, kWall);

    // The bay: its walls, ribs down them and girders over it
    for (const float side : {-1.0f, 1.0f})
    {
        const float x0 = side < 0.0f ? -bayOuter : kBayHalf;
        const float x1 = side < 0.0f ? -kBayHalf : bayOuter;
        b.WallPiece("ship_bay_wall", {x0, 0.0f, kBayFront}, {x1, kBayTop, kBayBack}, kBayWall);
    }
    BayDressing(b);
}

// The first ship's rooms as rectangles: the cockpit (into the nose), the ops room, the corridor, the bunks, the galley, the loadout room, the bay, the engine room
std::vector<glm::vec4> StarterRooms()
{
    return {{-kHalf, kNoseFloor, kHalf, kOpsFront},
            {-kHalf, kOpsFront, kHalf, kCrewFront},
            {-kCorridor, kCrewFront, kCorridor, kBayFront},
            {-kHalf, kCrewFront, -kCorridor, kBunksBack},
            {-kHalf, kBunksBack, -kCorridor, kBayFront},
            {kCorridor, kCrewFront, kHalf, kBayFront},
            {-kBayHalf, kBayFront, kBayHalf, kBayBack},
            {-kHalf, kBayBack, kHalf, kStern}};
}

// A later ship's rooms, as Builder builds them from its model's markers (ShipLayout)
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
        b.WallPiece(piece.bay ? "ship_bay_wall" : "ship_wall", piece.min, piece.max, piece.bay ? bayWall : wall);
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
    // A frame round each doorway on both faces of its wall
    for (const ShipLayout::Box& door : layout.doors)
    {
        if (door.name == "door_hatch")
        {
            continue;
        }
        const glm::vec3 size = door.max - door.min;
        const bool acrossZ = size.z <= size.x;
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
        // A pressure door's slot, dark in the doorway's port side
        if (door.name.rfind("door_pressure", 0) == 0)
        {
            b.Decal("ship_door_slot", {-kDoorHalf - 0.002f, 0.0f, door.min.z + 0.03f}, {-kDoorHalf + 0.004f, kDoorTop + 0.05f, door.max.z - 0.03f},
                    Glow(glm::vec3(0.02f), 0.0f));
        }
    }
    for (const ShipLayout::Flight& flight : layout.flights)
    {
        b.Stairs("ship_stairs", flight, deck);
    }
}

// What of a later ship is panelled, and what stands in its way
ShipPanels::Plan RoomsToPanel(const ShipLayout& layout)
{
    ShipPanels::Plan made;
    for (const ShipLayout::Room& room : layout.rooms)
    {
        if (room.bay)
        {
            continue;
        }
        made.rooms.push_back({room.min, room.max});
        // Whatever is fitted in a slot has the walls to itself
        if (room.name.find("slot_") != std::string::npos)
        {
            made.bare.push_back({room.min, room.max});
        }
    }
    for (const ShipLayout::Box& well : layout.wells)
    {
        made.clear.push_back({well.min, well.max});
    }
    for (const ShipLayout::Flight& flight : layout.flights)
    {
        const glm::vec3 way{std::sin(flight.yaw), 0.0f, std::cos(flight.yaw)};
        const glm::vec3 across{way.z, 0.0f, -way.x};
        const glm::vec3 end = flight.foot + way * flight.run + glm::vec3(0.0f, flight.rise + 1.0f, 0.0f);
        const glm::vec3 half = glm::abs(across) * (flight.width * 0.5f + 0.05f);
        made.clear.push_back({glm::min(flight.foot, end) - half, glm::max(flight.foot, end) + half});
    }
    for (const Ladder& ladder : layout.ladders)
    {
        const glm::vec3 half{ladder.width * 0.5f + 0.15f, 0.0f, ladder.width * 0.5f + 0.15f};
        made.clear.push_back({ladder.foot - half, ladder.foot + half + glm::vec3(0.0f, ladder.height + 1.2f, 0.0f)});
    }
    for (const ShipLayout::Shaft& shaft : layout.shafts)
    {
        // Its doors and what is beside them
        const glm::vec3 half{ShipLayout::kShaftHalf + 0.35f, 0.0f, ShipLayout::kShaftHalf + 0.35f};
        made.clear.push_back({shaft.centre - half - glm::vec3(0.0f, 0.1f, 0.0f), shaft.centre + half + glm::vec3(0.0f, ShipLayout::DeckFloor(shaft.high - shaft.low) + 2.75f, 0.0f)});
    }
    return made;
}

// The bay's own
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
    // Yellow round the doors, for where not to stand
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
    // The shaft through the belly under the doors, lined
    b.Shape("ship_bay_shaft", {-kDoorsHalfX - 0.05f, -0.9f, kDoorsFront}, {-kDoorsHalfX, -kSlab, kDoorsBack}, kHullDark);
    b.Shape("ship_bay_shaft", {kDoorsHalfX, -0.9f, kDoorsFront}, {kDoorsHalfX + 0.05f, -kSlab, kDoorsBack}, kHullDark);
    b.Shape("ship_bay_shaft", {-kDoorsHalfX - 0.05f, -0.9f, kDoorsFront - 0.05f}, {kDoorsHalfX + 0.05f, -kSlab, kDoorsFront}, kHullDark);
    b.Shape("ship_bay_shaft", {-kDoorsHalfX - 0.05f, -0.9f, kDoorsBack}, {kDoorsHalfX + 0.05f, -kSlab, kDoorsBack + 0.05f}, kHullDark);
}

// The hatch's frame inside, and the slot it slides aft into (HatchModel)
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

// The outside

// A part of the hull model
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
// A fitting painted like the hull
void PaintedLikeHull(ModelAsset& model)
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
        part.surface = "helmet_composite";
        part.surfaceScale = 0.8f;
        part.surfaceOnThing = true;
        part.surfaceKeep = 0.0f;
        part.metallic = std::min(part.metallic, 0.55f);
        part.roughness = std::max(part.roughness, 0.5f);
    }
}

} // namespace

namespace
{
// The ship's models, by name, read once
std::map<std::string, std::shared_ptr<const ModelAsset>> g_models;
// Sites are planned on threads of their own
std::recursive_mutex g_reading;

std::shared_ptr<const ModelAsset> ShipModel(const std::string& name)
{
    const std::scoped_lock lock(g_reading);
    std::shared_ptr<const ModelAsset>& model = g_models[name];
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

// The kind of ship it is (ShipMap::SetKind), and each later kind's rooms as its model lays them out
// The crew's kind of ship, or for a moment another on the thread that makes it
struct CurrentKind
{
    const ShipKind* crews = &kShipKinds[0];
    static const ShipKind*& Other()
    {
        thread_local const ShipKind* other = nullptr;
        return other;
    }
    const ShipKind* Get() const { return Other() != nullptr ? Other() : crews; }
    operator const ShipKind*() const { return Get(); }
    const ShipKind* operator->() const { return Get(); }
    CurrentKind& operator=(const ShipKind* kind)
    {
        crews = kind;
        return *this;
    }
};
CurrentKind g_kind;

struct AsKind
{
    explicit AsKind(const ShipKind& kind) : was(CurrentKind::Other()) { CurrentKind::Other() = &kind; }
    ~AsKind() { CurrentKind::Other() = was; }
    AsKind(const AsKind&) = delete;
    AsKind& operator=(const AsKind&) = delete;
    const ShipKind* was;
};

const ShipLayout* LayoutOf(const ShipKind& kind)
{
    if (kind.starter)
    {
        return nullptr;
    }
    const std::scoped_lock lock(g_reading);
    static std::map<std::string, ShipLayout> read;
    const auto found = read.find(kind.id);
    if (found != read.end())
    {
        return &found->second;
    }
    return &(read[kind.id] = ShipLayout::Read(*ShipModel(kind.interiorModel)));
}

// How much stouter this kind's gear is than the starter's (ShipLayout::gearScale)
float GearScale()
{
    const ShipLayout* layout = LayoutOf(*g_kind);
    return layout != nullptr ? layout->gearScale : 1.0f;
}

// A fitting of the gear made as stout as this kind's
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

// A part's shape where it is in its model, as a mesh
MeshData PartMesh(const ModelPart& part)
{
    const ModelAsset none;
    MeshData out;
    out.Append(none.BuildPartMesh(part), part.LocalMatrix());
    return out;
}

glm::quat RampTurn(const ShipLayout::Ramp& ramp)
{
    return glm::angleAxis(std::atan2(ramp.down.x, ramp.down.z), glm::vec3(0.0f, 1.0f, 0.0f));
}

// How high the ground is from its hinge
float RampGround(const ShipLayout::Ramp& ramp)
{
    return kFieldGround + 0.12f - ramp.hinge.y;
}

// Whether a part of the hull's model or the rooms' is on the ship with this look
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
            // By everything any module puts there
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

void ShipMap::BuildFittings(Scene& scene, MeshLibrary& meshes, std::shared_ptr<ModelAsset> made)
{
    // What is in the rooms
    ClearFittings(scene);
    // Every place to sit, in the model's order whatever is in the slots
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
    const auto model = made != nullptr ? std::move(made) : std::make_shared<ModelAsset>(FittingsModel(m_look));
    m_fittings.SetMerged(true);
    m_fittings.Build(scene, meshes, nullptr, model, Pose(glm::vec3(0.0f)), 0, "ship_fittings_");
    m_fittings.SetWeathering(scene, 0.0f);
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
    // The suit locker
    const auto locker = std::make_shared<ModelAsset>(*ShipModel("suit_locker"));
    m_suitLocker.SetMerged(true);
    m_suitLocker.Build(scene, meshes, nullptr, locker, SuitLocker(), 0, "ship_suit_locker_");
    m_suitLocker.SetWeathering(scene, 0.0f);
    makeSolid(*locker, SuitLocker(), m_suitLockerBodies);
    const auto control = std::make_shared<ModelAsset>(*ShipModel("door_control"));
    for (int which = 0; which < kHatchControls; ++which)
    {
        m_hatchControls[which].Build(scene, meshes, nullptr, control, HatchControl(which), 0, "hatch_control_" + std::to_string(which) + "_");
    }
}

namespace
{
// The flap over a later kind's way in, where her skin was cut for headroom (hullkit.py's notch)
constexpr const char* kWayFlap = "fx_wayflap_";

// A part of her hull in the campaign's paint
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

namespace
{
// All of a hull that is solid, as one mesh
MeshData ShellOf(const ModelAsset& hull)
{
    MeshData shell;
    for (const ModelPart& part : hull.parts)
    {
        if (!part.visible || part.name.rfind("fx_", 0) == 0)
        {
            continue;
        }
        const glm::mat4 at = hull.PartMatrixAt(part, nullptr, 0.0f);
        const MeshData piece = hull.BuildPartMesh(part);
        const auto base = static_cast<uint32_t>(shell.vertices.size());
        for (MeshVertex vertex : piece.vertices)
        {
            vertex.position = glm::vec3(at * glm::vec4(vertex.position, 1.0f));
            shell.vertices.push_back(vertex);
        }
        for (const uint32_t index : piece.indices)
        {
            shell.indices.push_back(base + index);
        }
    }
    return shell;
}
} // namespace

void ShipMap::MakeHullSolid(const PhysicsWorld::PreparedMesh& shell)
{
    if (m_physics == nullptr)
    {
        return;
    }
    if (m_hullBody.IsValid())
    {
        m_physics->DestroyBody(m_hullBody);
        m_hullBody = {};
    }
    if (!shell.Valid())
    {
        return;
    }
    Transform where;
    where.position = kOrigin;
    m_hullBody = m_physics->CreateMeshBody(shell, where);
    m_physics->SetOverlapGroup(m_hullBody, m_group);
    m_physics->SetTag(m_hullBody, Surfaces::StepOfSet("", true));
}

std::vector<uint8_t> ShipMap::TopView(const ModelAsset& hull, int size)
{
    struct Corner
    {
        glm::vec3 at;
        glm::vec3 colour;
    };
    std::vector<Corner> corners; // three to a triangle
    glm::vec3 low{1.0e9f};
    glm::vec3 high{-1.0e9f};
    for (const ModelPart& part : hull.parts)
    {
        if (!part.visible || part.glass > 0.0f || part.name.rfind("fx_", 0) == 0)
        {
            continue;
        }
        const glm::mat4 at = hull.PartMatrixAt(part, nullptr, 0.0f);
        const MeshData piece = hull.BuildPartMesh(part);
        for (const uint32_t index : piece.indices)
        {
            const MeshVertex& vertex = piece.vertices[index];
            const glm::vec3 painted{static_cast<float>(vertex.color & 0xFFu), static_cast<float>((vertex.color >> 8) & 0xFFu), static_cast<float>((vertex.color >> 16) & 0xFFu)};
            corners.push_back({glm::vec3(at * glm::vec4(vertex.position, 1.0f)), part.color * painted / 255.0f});
            low = glm::min(low, corners.back().at);
            high = glm::max(high, corners.back().at);
        }
    }
    std::vector<uint8_t> picture(static_cast<size_t>(size) * static_cast<size_t>(size) * 4, 0);
    if (corners.empty())
    {
        return picture;
    }
    // Three points a side for each of the picture's
    constexpr int kFine = 3;
    const int wide = size * kFine;
    const float scale = static_cast<float>(wide) * 0.94f / std::max({high.x - low.x, high.z - low.z, 0.1f});
    const glm::vec2 middle{(low.x + high.x) * 0.5f, (low.z + high.z) * 0.5f};
    std::vector<float> top(static_cast<size_t>(wide) * static_cast<size_t>(wide), -1.0e9f);
    std::vector<glm::vec3> colour(top.size(), glm::vec3(0.0f));
    const glm::vec3 light = glm::normalize(glm::vec3(-0.6f, 1.0f, -0.45f));
    for (size_t t = 0; t + 2 < corners.size(); t += 3)
    {
        const auto seen = [&](size_t k)
        {
            const glm::vec3& at = corners[t + k].at;
            return glm::vec3((at.x - middle.x) * scale + static_cast<float>(wide) * 0.5f, (at.z - middle.y) * scale + static_cast<float>(wide) * 0.5f, at.y);
        };
        const glm::vec3 a = seen(0);
        const glm::vec3 b = seen(1);
        const glm::vec3 c = seen(2);
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1.0e-6f)
        {
            continue;
        }
        glm::vec3 normal = glm::cross(corners[t + 1].at - corners[t].at, corners[t + 2].at - corners[t].at);
        normal = glm::normalize(normal.y < 0.0f ? -normal : normal);
        const glm::vec3 lit = corners[t].colour * (0.25f + 1.1f * std::max(glm::dot(normal, light), 0.0f));
        const int x0 = std::clamp(static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))), 0, wide - 1);
        const int x1 = std::clamp(static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))), 0, wide - 1);
        const int y0 = std::clamp(static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))), 0, wide - 1);
        const int y1 = std::clamp(static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))), 0, wide - 1);
        for (int y = y0; y <= y1; ++y)
        {
            for (int x = x0; x <= x1; ++x)
            {
                const glm::vec2 p{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
                const float u = ((p.x - a.x) * (c.y - a.y) - (p.y - a.y) * (c.x - a.x)) / area;
                const float v = ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / area;
                if (u < 0.0f || v < 0.0f || u + v > 1.0f)
                {
                    continue;
                }
                const float over = a.z + (b.z - a.z) * u + (c.z - a.z) * v;
                const size_t at = static_cast<size_t>(y) * static_cast<size_t>(wide) + static_cast<size_t>(x);
                if (over > top[at])
                {
                    top[at] = over;
                    colour[at] = lit;
                }
            }
        }
    }
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            glm::vec3 sum{0.0f};
            int there = 0;
            for (int k = 0; k < kFine * kFine; ++k)
            {
                const size_t at = static_cast<size_t>(y * kFine + k / kFine) * static_cast<size_t>(wide) + static_cast<size_t>(x * kFine + k % kFine);
                if (top[at] > -1.0e8f)
                {
                    sum += colour[at];
                    ++there;
                }
            }
            uint8_t* out = &picture[(static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)) * 4];
            if (there > 0)
            {
                const glm::vec3 shown = glm::pow(glm::clamp(sum * 1.5f / static_cast<float>(there), glm::vec3(0.0f), glm::vec3(1.0f)), glm::vec3(1.0f / 2.2f));
                out[0] = static_cast<uint8_t>(shown.x * 255.0f);
                out[1] = static_cast<uint8_t>(shown.y * 255.0f);
                out[2] = static_cast<uint8_t>(shown.z * 255.0f);
                out[3] = static_cast<uint8_t>(there * 255 / (kFine * kFine));
            }
        }
    }
    return picture;
}

void ShipMap::ReadModels()
{
    std::vector<std::string> names;
    std::unique_lock lock(g_reading);
    for (const ShipKind& kind : kShipKinds)
    {
        for (const char* name : {kind.hullModel, kind.interiorModel})
        {
            if (const auto found = g_models.find(name); found == g_models.end() || found->second == nullptr)
            {
                names.emplace_back(name);
            }
        }
    }
    if (names.empty())
    {
        return;
    }
    lock.unlock();
    std::map<std::string, std::shared_ptr<const ModelAsset>> read = LoadingAside(
        [names]
        {
            std::map<std::string, std::shared_ptr<const ModelAsset>> made;
            for (const std::string& name : names)
            {
                if (std::shared_ptr<const ModelAsset> model = Vehicles::Load(name))
                {
                    made.emplace(name, std::move(model));
                }
            }
            return made;
        });
    lock.lock();
    for (auto& [name, model] : read)
    {
        std::shared_ptr<const ModelAsset>& here = g_models[name];
        here = here == nullptr ? std::move(model) : here;
    }
}

ModelAsset ShipMap::HullModel(const ShipHullLook& look, bool stage)
{
    // The modelled outside (Assets/Models/Source/Ships/promise_hull.py)
    ModelAsset model;
    model.name = "ship_hull";
    for (const ModelPart& from : ShipModel(g_kind->hullModel)->parts)
    {
        std::string partName = from.name;
        // "stage_": only on the stage, where there are no rooms behind it
        if (partName.rfind("stage_", 0) == 0)
        {
            if (!stage)
            {
                continue;
            }
            partName = partName.substr(6);
        }
        // The flap over the way in is shut on the stage
        if (!ShownForLook(partName, look) || (!stage && partName.rfind(kWayFlap, 0) == 0))
        {
            continue;
        }
        ModelPart part = from;
        part.name = partName;
        model.parts.push_back(std::move(part));
    }
    HullPattern::Lay(model, look.pattern);
    for (ModelPart& part : model.parts)
    {
        Paint(part, look);
    }
    int count = 0;
    const auto name = [&](const char* stem) { return std::string(stem) + "_" + std::to_string(count++); };
    const glm::vec3 dark{0.12f, 0.12f, 0.13f};
    const glm::vec3 accent = look.accent;
    const float outer = kHalf + kWallT;
    const float bayOuter = kBayHalf + kWallT;
    const float skinX = -(outer + 0.25f);
    if (g_kind->starter)
    {
        // The boarding door's opening lined, the skin to the wall
        const float doorFrom = KestrelStation::kAirlockFrom - 0.02f;
        const float doorTo = KestrelStation::kAirlockTo + 0.02f;
        HullBox(model, name("door_sill"), {skinX - 0.012f, kStairSlotTop, doorFrom}, {-outer, -0.014f, doorTo}, dark, 0.6f, 0.6f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotTop, kStairSlotFrom + 0.005f}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, doorFrom},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotTop, doorTo}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, kStairSlotTo - 0.005f},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotLow - 0.04f, kStairSlotFrom - 0.04f},
                {-kHalf + 0.1f, kStairSlotLow + 0.006f, kStairSlotTo + 0.04f}, dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotLow + 0.006f, kStairSlotFrom - 0.04f}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, kStairSlotFrom + 0.006f},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_lining"), {skinX + 0.005f, kStairSlotLow + 0.006f, kStairSlotTo - 0.006f}, {-kHalf + 0.1f, kStairSlotTop + 0.03f, kStairSlotTo + 0.04f},
                dark, 0.8f, 0.3f);
        HullBox(model, name("slot_back"), {-kHalf + 0.1f, kStairSlotLow - 0.04f, kStairSlotFrom - 0.04f}, {-kHalf + 0.14f, kStairSlotTop + 0.03f, kStairSlotTo + 0.04f},
                {0.05f, 0.05f, 0.055f}, 0.9f, 0.0f);
        HullBox(model, name("door_lining"), {skinX - 0.012f, -0.02f, doorFrom}, {-outer, kDoorTop + 0.1f, doorFrom + 0.06f}, dark, 0.6f, 0.6f);
        HullBox(model, name("door_lining"), {skinX - 0.012f, -0.02f, doorTo - 0.06f}, {-outer, kDoorTop + 0.1f, doorTo}, dark, 0.6f, 0.6f);
        // Each piece a little inside the next
        HullBox(model, name("door_lining"), {skinX + 0.01f, kDoorTop, doorFrom + 0.06f}, {-outer - 0.01f, kDoorTop + 0.09f, doorTo - 0.06f}, dark, 0.6f, 0.6f);
        HullBox(model, name("door_frame"), {skinX - 0.06f, kStairSlotTop + 0.015f, doorFrom - 0.12f}, {skinX + 0.02f, kDoorTop + 0.22f, doorFrom}, accent, 0.6f);
        HullBox(model, name("door_frame"), {skinX - 0.06f, kStairSlotTop + 0.015f, doorTo}, {skinX + 0.02f, kDoorTop + 0.22f, doorTo + 0.12f}, accent, 0.6f);
        HullBox(model, name("door_frame"), {skinX - 0.065f, kDoorTop + 0.105f, doorFrom + 0.005f}, {skinX + 0.025f, kDoorTop + 0.235f, doorTo - 0.005f}, accent,
                0.6f);
        // The windows' and the portholes' openings lined, the skin to the wall
        for (const float s : {-1.0f, 1.0f})
        {
            if (!g_kind->starter)
            {
                break; // A later kind's windows are lined in its model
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
        // A later kind's rooms on the stage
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
                    continue; // Its lights are out, shut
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
        // What the rooms are on the stage
        const glm::vec3 coreColour{0.05f, 0.05f, 0.06f};
        const float front = kNose - kWallT;
        const float coreBay = kBayFront - kWallT - 0.08f;
        const float coreAft = kBayBack + kWallT + 0.08f;
        HullBox(model, name("core"), {-outer + 0.07f, -kSlab + 0.05f, front + 0.05f}, {outer - 0.07f, kRoof - 0.05f, coreBay}, coreColour, 0.9f);
        HullBox(model, name("core"), {-bayOuter + 0.05f, -kSlab + 0.05f, coreBay}, {bayOuter - 0.05f, kBayRoof - 0.05f, coreAft}, coreColour, 0.9f);
        HullBox(model, name("core"), {-outer + 0.05f, -kSlab + 0.05f, coreAft}, {outer - 0.05f, kRoof - 0.05f, kStern + kWallT - 0.05f}, coreColour, 0.9f);
        // The cockpit's side windows and the portholes lit from within
        const glm::vec3 lit{0.55f, 0.45f, 0.3f};
        // Inside the openings' linings, clear of them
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
    GearHousings(model, look.primary);
    if (stage)
    {
        // The doors under her bay, shut
        const std::shared_ptr<ModelAsset> doors = Vehicles::Load("hangar_doors");
        const glm::mat4 bay = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, kDeck, (kDoorsFront + kDoorsBack) * 0.5f));
        for (const ModelPart& part : doors->parts)
        {
            if (!part.visible || part.name.starts_with("solid_"))
            {
                continue;
            }
            ModelPart placed = part;
            placed.name = name("bay_door");
            placed.shape = PartShape::Mesh;
            placed.mesh.Clear();
            placed.mesh.Append(doors->BuildPartMesh(part), bay * doors->PartMatrixAt(part, nullptr, 0.0f));
            placed.parent.clear();
            placed.position = glm::vec3(0.0f);
            placed.rotation = glm::vec3(0.0f);
            placed.size = glm::vec3(1.0f);
            model.parts.push_back(std::move(placed));
        }
        // Dark glass with the light of the rooms low behind it
        for (ModelPart& part : model.parts)
        {
            if (part.name.starts_with("fx_glass"))
            {
                part.color = {0.05f, 0.047f, 0.04f};
                part.emissive = 1.0f;
                part.roughness = 0.05f;
                part.metallic = 0.5f;
            }
        }
    }
    return model;
}

namespace
{
// The glass in the ship's windows, where the stage has it lit from within
ModelAsset PanesModel()
{
    ModelAsset model;
    model.name = "ship_panes";
    const auto clear = [&](ModelPart part)
    {
        part.name = "pane_" + std::to_string(model.parts.size());
        part.parent.clear();
        part.color = {0.08f, 0.1f, 0.12f};
        part.metallic = 0.4f;
        part.roughness = 0.04f;
        part.emissive = 0.0f;
        part.glass = 0.1f;
        part.surface.clear();
        model.parts.push_back(part);
    };
    const std::shared_ptr<const ModelAsset> hull = ShipModel(g_kind->hullModel);
    for (const ModelPart& part : hull->parts)
    {
        if (part.name.rfind("stage_fx_glass", 0) == 0)
        {
            clear(part);
        }
    }
    if (LayoutOf(*g_kind) == nullptr)
    {
        // The first ship's side windows and portholes, as its hull is cut for them
        const auto pane = [&](float x, const Opening& o)
        {
            ModelAsset one;
            HullBox(one, "pane", {x - 0.008f, o.bottom - 0.02f, o.from - 0.02f}, {x + 0.008f, o.top + 0.02f, o.to + 0.02f}, glm::vec3(0.1f), 0.04f);
            clear(one.parts.front());
        };
        const float skin = kHalf + kWallT * 0.5f;
        pane(-skin, kSideWindow);
        pane(skin, kSideWindow);
        for (const Opening& porthole : kPortholes)
        {
            pane(-skin, porthole);
        }
    }
    return model;
}

// Each of the outpost's lamps from one kept ready (Build)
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
    // Its lamps lit while it is there
    if (m_lights != nullptr && m_lights->Powered(kFieldCircuit) != shown)
    {
        m_lights->SetPowered(kFieldCircuit, shown);
    }
    if (shown && (!m_field.Built() || !(look == m_fieldLook)))
    {
        MakeField(scene, meshes, look);
    }
    m_fieldAhead = m_fieldAhead && !shown;
    // Taken off: hidden, and the frame after, gone
    if (!shown && !m_fieldShown && m_field.Built() && !m_fieldAhead)
    {
        m_field.Clear(scene, m_physics);
        m_fieldDressing.Clear(scene, nullptr);
        m_fieldThings.Clear(scene, m_physics);
        ClearBeacons(scene);
    }
    m_fieldShown = shown;
    if (m_field.Built())
    {
        m_field.SetHidden(scene, !shown || (m_showingStage && !m_stageAtShip));
        m_fieldDressing.SetHidden(scene, !shown || (m_showingStage && !m_stageAtShip));
        m_fieldThings.SetHidden(scene, !shown || m_fieldAway || (m_showingStage && !m_stageAtShip));
    }
}

void ShipMap::MakeField(Scene& scene, MeshLibrary& meshes, const FieldLook& look)
{
    if (!m_built)
    {
        return;
    }
    m_fieldAhead = true;
    // Made again only for another outpost or another world's colours
    if (!m_field.Built() || !(look == m_fieldLook))
    {
        m_fieldLook = look;
        m_field.Clear(scene, m_physics);
        m_fieldDressing.Clear(scene, nullptr);
        m_fieldThings.Clear(scene, m_physics);
        const std::shared_ptr<const Outpost::Layout> layout = Outpost::Generate(look.seed, look.ground, look.rock, look.style, look.berth);
        const std::vector<glm::vec3>& beacons = layout->beacons;
        // A light in each beacon
        ClearBeacons(scene);
        if (!beacons.empty())
        {
            // Round the lamp's glass (Works::Beacon)
            MeshData glass = Primitives::Cylinder(0.118f, 0.145f, 20);
            glass.Append(Primitives::Sphere(0.118f, 20, 12), glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.075f, 0.0f)));
            const MeshHandle mesh = meshes.Upload(glass, "outpost_beacon_light");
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
        // Drawn merged
        m_field.SetMerged(true);
        m_fieldDressing.SetMerged(true);
        m_field.Build(scene, meshes, m_physics, LoadingAside([&layout] { return std::make_shared<ModelAsset>(layout->solid); }), Pose(glm::vec3(0.0f)), m_fieldGroup, "outpost_");
        m_fieldDressing.Build(scene, meshes, nullptr, LoadingAside([&layout] { return std::make_shared<ModelAsset>(layout->dressing); }), Pose(glm::vec3(0.0f)), 0, "outpost_dressing_");
        // Its walls and roofs stop its lamps
        m_field.SetLevel(scene);
        FarVisible(scene, m_field);
        FarVisible(scene, m_fieldDressing);
        m_fieldThings.Build(scene, meshes, m_physics, layout->props, kOutpostGreen, look.trees, kOrigin, m_fieldGroup);
        AimFieldLamps(m_lights, m_fieldLamps, kOrigin, layout->lamps, kFieldCircuit);
        m_fieldLampsOpen.clear();
        m_field.SetHidden(scene, !m_fieldShown);
        m_fieldDressing.SetHidden(scene, !m_fieldShown);
        m_fieldThings.SetHidden(scene, !m_fieldShown || m_fieldAway);
    }
}

void ShipMap::SetStageAtShip(bool atShip)
{
    if (atShip != m_stageAtShip)
    {
        m_stageAtShip = atShip;
        // Which ship is shown is looked at again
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
// A door's leaf: a frame round two raised panels on each face, a painted band between them. `across` is the axis it is wide along (0 or 2)
void DoorLeaf(ModelAsset& model, const std::string& name, const glm::vec3& lo, const glm::vec3& hi, int across)
{
    const int thin = 2 - across;
    const auto piece = [&](const char* part, float a0, float a1, float y0, float y1, float t0, float t1, const glm::vec3& colour, float roughness,
                           const char* surface)
    {
        glm::vec3 from{0.0f, y0, 0.0f};
        glm::vec3 to{0.0f, y1, 0.0f};
        from[across] = a0;
        to[across] = a1;
        from[thin] = t0;
        to[thin] = t1;
        ModelPart& made = HullBox(model, part[0] == '\0' ? name : "fx_" + name + part, from, to, colour, roughness);
        if (surface != nullptr)
        {
            made.surface = surface;
            made.surfaceScale = 0.8f;
            made.surfaceKeep = 0.0f;
            made.surfaceOnThing = true;
        }
    };
    const glm::vec3 body{0.4f, 0.42f, 0.44f};
    const glm::vec3 raised{0.62f, 0.64f, 0.65f};
    const glm::vec3 dark{0.07f, 0.075f, 0.08f};
    const float a0 = lo[across];
    const float a1 = hi[across];
    const float t0 = lo[thin];
    const float t1 = hi[thin];
    piece("", a0, a1, lo.y, hi.y, t0 + 0.02f, t1 - 0.02f, body, 0.55f, "helmet_composite");
    constexpr float kBandLow = 0.98f;
    constexpr float kBandHigh = 1.16f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float face = side < 0.0f ? t0 : t1;
        const auto skin = [&](const char* part, float b0, float b1, float y0, float y1, float deep, const glm::vec3& colour, float roughness,
                              const char* surface)
        {
            const float from = side < 0.0f ? face + 0.02f - deep : face - 0.02f;
            piece(part, b0, b1, y0, y1, from, from + deep, colour, roughness, surface);
        };
        // Seams under the panels' edges, then the panels
        for (const glm::vec2& tall : {glm::vec2(lo.y + 0.12f, kBandLow - 0.07f), glm::vec2(kBandHigh + 0.07f, hi.y - 0.14f)})
        {
            skin("_seam", a0 + 0.1f, a1 - 0.1f, tall.x, tall.y, 0.004f, dark, 0.9f, nullptr);
            skin("_panel", a0 + 0.115f, a1 - 0.115f, tall.x + 0.015f, tall.y - 0.015f, 0.02f, raised, 0.5f, "helmet_composite");
        }
        skin("_band", a0 + 0.004f, a1 - 0.004f, kBandLow, kBandHigh, 0.008f, {0.78f, 0.56f, 0.09f}, 0.6f, "helmet_composite");
        skin("_trim", a0 + 0.004f, a1 - 0.004f, kBandLow - 0.02f, kBandLow, 0.01f, dark, 0.7f, nullptr);
        skin("_trim", a0 + 0.004f, a1 - 0.004f, kBandHigh, kBandHigh + 0.02f, 0.01f, dark, 0.7f, nullptr);
        skin("_kick", a0 + 0.02f, a1 - 0.02f, lo.y + 0.02f, lo.y + 0.1f, 0.006f, dark, 0.6f, "deck_plate");
        // The rubber it shuts against
        skin("_seal", a0, a0 + 0.02f, lo.y, hi.y, 0.012f, dark, 0.85f, nullptr);
        skin("_seal", a1 - 0.02f, a1, lo.y, hi.y, 0.012f, dark, 0.85f, nullptr);
    }
    Vehicles::Join(model);
}

// The starter's hatch opening
constexpr const char* kHatchClip = "open";
constexpr float kHatchUnbolts = 0.22f;
constexpr float kHatchSeconds = 1.15f;
} // namespace

ModelAsset ShipMap::HatchModel()
{
    // The boarding door's hatch
    ModelAsset model;
    model.name = "hatch";
    const float x0 = -kHalf - kWallT + 0.03f;
    const float x1 = -kHalf - 0.03f;
    DoorLeaf(model, "airlock_hatch", {x0, 0.0f, KestrelStation::kAirlockFrom}, {x1, kDoorTop, KestrelStation::kAirlockTo}, 2);
    // Its bolts, two bars across it into the frame, drawn back before it moves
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

bool ShipMap::WayFlap(const ShipLayout::Ramp& ramp, const ShipHullLook& look, WayIn::Piece& piece)
{
    const std::shared_ptr<const ModelAsset> hull = ShipModel(g_kind->hullModel);
    const ModelSocket* hinge = hull->FindSocket("wayflap_hinge");
    const ModelSocket* edge = hull->FindSocket("wayflap_edge");
    if (hinge == nullptr || edge == nullptr)
    {
        return false;
    }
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
        Paint(part, look);
        part.shape = PartShape::Mesh;
        part.mesh.Clear();
        part.mesh.Append(PartMesh(from), to);
        part.position = glm::vec3(0.0f);
        part.rotation = glm::vec3(0.0f);
        part.size = glm::vec3(1.0f);
        piece.model.parts.push_back(std::move(part));
    }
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
        if (WayIn::Piece flap; i == 0 && WayFlap(layout->ramps[i], m_look, flap))
        {
            door.way.pieces.push_back(std::move(flap));
        }
        for (size_t k = 0; k < door.way.lamps.size() && k < m_wayLamps.size() && m_lights != nullptr; ++k)
        {
            const CinePose home{kOrigin + layout->ramps[i].hinge, RampTurn(layout->ramps[i])};
            m_lights->Retune(m_wayLamps[k], home.Apply(door.way.lamps[k].at), home.rotation * door.way.lamps[k].direction, {0.86f, 0.93f, 1.0f}, 0.0f, 7.0f,
                             60.0f, 110.0f, 0);
            // Nothing over the deck lit through it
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
            prop.SetLevel(scene);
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
        // Moved by hand while it moves, and at rest part of the level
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
                    m_physics->SetTransform(door.bodies[body], stands); // Set, not driven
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
    // Heard as it goes
    for (const WayIn::Cue& cue : {WayIn::Cue{0.02f, "World/breaker", {}, 0.7f, 0.9f}, WayIn::Cue{kHatchUnbolts, "World/door", {}, 0.9f, 0.8f},
                                  WayIn::Cue{0.93f, "World/crate_close", {}, 0.7f, 0.7f}})
    {
        if ((cue.open > before) != (cue.open > m_hatchSlide))
        {
            m_wayCues.push_back(cue);
            m_wayCues.back().at = kOrigin + glm::vec3(-kHalf, 1.2f, (KestrelStation::kAirlockFrom + KestrelStation::kAirlockTo) * 0.5f);
        }
    }
    // Eased, as a heavy thing on runners moves
    const float eased = Eased((m_hatchSlide - kHatchUnbolts) / (1.0f - kHatchUnbolts));
    m_hatch.Show(scene, Pose(glm::vec3(0.0f, 0.0f, eased * (KestrelStation::kAirlockTo - KestrelStation::kAirlockFrom + 0.05f)), 0.0f), kHatchClip, m_hatchSlide);
}

namespace
{
// A pressure door's bulkhead (0 forward, 1 aft)
void PressureDoorFaces(int which, float& z0, float& z1)
{
    z0 = which == 0 ? kBayFront - kWallT : kBayBack;
    z1 = z0 + kWallT;
}
constexpr float kPressureDoorSlide = 2.0f * kDoorHalf + 0.05f;
constexpr float kPressureDoorSeconds = 1.6f; // heavy: slower than the hatch
constexpr float kBayRefillSeconds = 5.0f;
} // namespace

ModelAsset ShipMap::PressureDoorModel(int which)
{
    float z0 = 0.0f;
    float z1 = 0.0f;
    PressureDoorFaces(which, z0, z1);
    ModelAsset model;
    model.name = "pressure_door_" + std::to_string(which);
    DoorLeaf(model, "pressure_door", {-kDoorHalf - 0.04f, 0.0f, z0 + 0.035f}, {kDoorHalf, kDoorTop + 0.04f, z1 - 0.035f}, 0);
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
    // Left sealed with nothing to finish it
    if (settle && m_baySealed && m_bayRate <= 0.0f)
    {
        PumpBay(false, kBayRefillSeconds);
    }
    // The pumps: out only while both doors are shut (the interlock)
    if (m_bayRate > 0.0f && (m_bayTarget > m_bayPressure || BayDoorsShut()))
    {
        const float step = m_bayRate * dt;
        m_bayPressure = m_bayTarget > m_bayPressure ? std::min(m_bayPressure + step, m_bayTarget) : std::max(m_bayPressure - step, m_bayTarget);
        if (m_bayPressure == m_bayTarget)
        {
            m_bayRate = 0.0f;
            // Full again
            if (m_bayPressure >= 1.0f)
            {
                m_baySealed = false;
            }
        }
    }

    for (int which = 0; which < 2; ++which)
    {
        PressureDoor& door = m_pressureDoors[which];
        // Open while the bay has air and is not sealed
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

    // The beacons turn while the bay is sealed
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
// The circuit a ship's lamps put away are on
constexpr int kParkedCircuit = 9005;
constexpr size_t kLampPool[3] = {ShipMap::kCeilingLamps, 40, 8};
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
        // The lamps for its rooms, kept ready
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
        // The bay's warning beacons, one over each pressure door
        for (int which = 0; which < 2; ++which)
        {
            const float into = which == 0 ? 1.0f : -1.0f;
            const float z = which == 0 ? kBayFront + 0.2f : kBayBack - 0.2f;
            m_bayWarnLamps[which] = lights->AddLamp(kOrigin + glm::vec3(0.0f, kDoorTop + 0.45f, z), {0.0f, -0.45f, into}, {1.0f, 0.55f, 0.12f}, 0.0f,
                                                    14.0f, 70.0f, 120.0f);
            lights->Bound(m_bayWarnLamps[which], kOrigin + glm::vec3(-kBayHalf, -0.05f, kBayFront), kOrigin + glm::vec3(kBayHalf, kBayTop, kBayBack));
        }
        m_fieldLamps.clear();
        for (size_t i = 0; i < kFieldLamps; ++i)
        {
            m_fieldLamps.push_back(lights->AddLamp(kOrigin, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, kSpareFieldCircuit));
        }
        for (int& lamp : m_wayLamps)
        {
            lamp = lights->AddLamp(kOrigin, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, 0);
        }
        lights->SetPowered(kFieldCircuit, false);
        lights->SetPowered(kSpareFieldCircuit, false);
    }

    m_bayDoors.Build(scene, meshes, &physics, Vehicles::Load("hangar_doors"), Pose({0.0f, kDeck, (kDoorsFront + kDoorsBack) * 0.5f}), group,
                     "ship_bay_");
    // The doors shut keep the bay's light in
    m_bayDoors.SetLevel(scene);
    m_bayDoors.SetOverGround(scene);
    m_shuttle.Build(scene, meshes, &physics, Vehicles::Load("shuttle"), Pose(kShuttleHome), group, "ship_shuttle_");
    m_shuttle.SetWeathering(scene, 0.0f);
    // A lamp lit in its cabin, which goes with it when it flies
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
    m_panes.Clear(scene, nullptr);
    if (m_hullBody.IsValid())
    {
        m_physics->DestroyBody(m_hullBody);
        m_hullBody = {};
    }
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

namespace
{
// The rooms of the kind of ship it is, their walls and decks and panels
void RaiseRooms(Builder& b, const ShipLayout* layout)
{
    if (layout == nullptr)
    {
        BuildStructure(b);
        HatchFrame(b);
        // The bay has ribs of its own
        std::vector<ShipPanels::Box> rooms;
        for (const glm::vec4& room : StarterRooms())
        {
            if (room.x > -kBayHalf + 0.1f)
            {
                rooms.push_back({{room.x, 0.0f, std::max(room.y, kNose)}, {room.z, kTop, room.w}});
            }
        }
        ShipPanels::Plan plan;
        plan.rooms = rooms;
        plan.uppers = false;
        b.Panels(plan, ShipModel(g_kind->interiorModel).get());
    }
    else
    {
        BuildLayout(b, *layout);
        BayDressing(b);
        b.Panels(RoomsToPanel(*layout), ShipModel(g_kind->interiorModel).get());
    }
}
} // namespace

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
        Builder b(map);
        RaiseRooms(b, layout);
    }
    BuildFittings(scene, meshes);
    const std::shared_ptr<const ModelAsset> fittings = ShipModel(g_kind->interiorModel);
    // Its outside, drawn round the rooms and never solid
    const auto hull = std::make_shared<ModelAsset>(HullModel(m_look));
    m_hull.Build(scene, meshes, nullptr, hull, Pose(glm::vec3(0.0f)), 0, "ship_hull_");
    m_hull.SetOverGround(scene);
    m_panes.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(PanesModel()), Pose(glm::vec3(0.0f)), 0, "ship_pane_");
    MakeHullSolid(PhysicsWorld::PrepareMesh(ShellOf(*hull)));
    m_stageHull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(HullModel(m_look, true)), {kStage, {1.0f, 0.0f, 0.0f, 0.0f}}, 0,
                      "ship_stage_");
    // A later kind's ramps, its way in
    BuildRamps(scene, meshes);
    // Its landing gear and boarding stair, round the rooms and on the stage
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
            continue; // No stair: its ramps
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
    PaintGear(scene);
    m_hullsFar = false;
    m_showSet = false;
    SetEngines(scene, m_burn);
    SetLift(scene, m_lift);

    // Its lamps, where its fittings' model has them
    m_bayFloods.clear();
    m_bayLitOpen = false;
    if (m_lights != nullptr)
    {
        size_t used[3] = {0, 0, 0};
        for (const int index : m_briefingLamps)
        {
            m_lights->TurnDown(index, 1.0f);
        }
        m_briefingLamps.clear();
        float screenWide = 0.0f;
        const glm::vec3 table = BriefingScreen(0, screenWide).position - kOrigin;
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
                // Its room (the smallest round it), from its floor to its ceiling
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
            // Down the middle of a narrow way, not across it
            const bool along = ceiling && high.x - low.x < 2.6f && high.z - low.z > high.x - low.x;
            m_lights->Refit(scene, index, kOrigin + at, {0.0f, -1.0f, 0.0f}, range, 0, along ? glm::half_pi<float>() : 0.0f);
            m_lights->Bound(index, kOrigin + low, kOrigin + high);
            if (!flood && glm::all(glm::greaterThanEqual(table, low - glm::vec3(0.3f))) && glm::all(glm::lessThanEqual(table, high + glm::vec3(0.3f))))
            {
                m_briefingLamps.push_back(index);
            }
            if (flood)
            {
                m_bayFloods.push_back(index);
            }
        }
        // A lamp in each lift's car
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
    // Its lifts: stopping at every deck their shafts pass, always powered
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

    // What WorldObjects puts aboard
    if (layout == nullptr)
    {
        m_placements.lockers.push_back({ToWorld({kHalf - 0.47f, kDeck, 0.75f}), glm::radians(90.0f)});
        m_placements.ammoCrates.push_back({ToWorld(kBenchAmmo), glm::radians(180.0f), true});
    }
    else
    {
        for (const ModelSocket& socket : fittings->sockets)
        {
            // Which way it faces out
            const glm::vec3 front = socket.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f);
            const float yaw = std::atan2(-front.x, -front.z);
            if (socket.name == "locker")
            {
                m_placements.lockers.push_back({kOrigin + socket.position, yaw});
            }
            else if (socket.name.rfind("ammo_", 0) == 0 && m_placements.ammoCrates.empty())
            {
                m_placements.ammoCrates.push_back({kOrigin + socket.position, yaw, true});
            }
        }
        for (Ladder ladder : layout->ladders)
        {
            ladder.foot += kOrigin;
            m_ladders.push_back(ladder);
        }
    }
}

void ShipMap::SetLook(Scene& scene, MeshLibrary& meshes, const ShipHullLook& look, bool aside)
{
    if (look == m_look && m_hull.Built())
    {
        return;
    }
    const bool refit = look.modules != m_look.modules;
    const bool reshaped = refit || look.drive != m_look.drive || look.sensors != m_look.sensors;
    Making made;
    if (aside && m_built)
    {
        if (m_making.valid() && m_making.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }
        if (!m_making.valid() || !(m_makingLook == look) || m_makingKind != g_kind)
        {
            m_makingLook = look;
            m_makingKind = g_kind;
            m_making = std::async(std::launch::async,
                                  [look, refit, reshaped, kind = g_kind.Get()]
                                  {
                                      const AsKind as(*kind);
                                      Making each{std::make_shared<ModelAsset>(HullModel(look)), std::make_shared<ModelAsset>(HullModel(look, true)), nullptr, {}};
                                      if (reshaped)
                                      {
                                          each.solid = PhysicsWorld::PrepareMesh(ShellOf(*each.hull));
                                      }
                                      if (refit)
                                      {
                                          each.fittings = std::make_shared<ModelAsset>(FittingsModel(look));
                                      }
                                      return each;
                                  });
            return;
        }
        made = m_making.get();
    }
    m_look = look;
    if (!m_built)
    {
        return;
    }
    if (refit)
    {
        BuildFittings(scene, meshes, made.fittings);
    }
    // Both outsides made again for it, where they are now
    const CinePose home = m_hull.Home();
    const CinePose stage = m_stageHull.Home();
    const auto hull = made.hull != nullptr ? made.hull : std::make_shared<ModelAsset>(HullModel(m_look));
    m_hull.Clear(scene, nullptr);
    m_stageHull.Clear(scene, nullptr);
    m_hull.Build(scene, meshes, nullptr, hull, home, 0, "ship_hull_");
    m_hull.SetOverGround(scene);
    if (reshaped)
    {
        MakeHullSolid(made.solid.Valid() ? made.solid : PhysicsWorld::PrepareMesh(ShellOf(*hull)));
    }
    m_stageHull.Build(scene, meshes, nullptr, made.stage != nullptr ? made.stage : std::make_shared<ModelAsset>(HullModel(m_look, true)), stage, 0, "ship_stage_");
    // The stair's flaps, in the paint
    BuildRamps(scene, meshes);
    for (int which = 0; which < 2 && g_kind->starter; ++which)
    {
        m_stairFlap[which].Clear(scene, nullptr);
        m_stairFlap[which].Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(StairFlapModel(m_look.primary)), Pose(glm::vec3(0.0f)), 0,
                                 which == 0 ? "ship_stair_flap_" : "ship_stage_stair_flap_");
        FarVisible(scene, m_stairFlap[which]);
    }
    PaintGear(scene);
    m_hullsFar = false;
    m_showSet = false;
    SetEngines(scene, m_burn);
    SetLift(scene, m_lift);
}

namespace
{
// The boarding stair
constexpr float kStairEdge = -5.3f;
constexpr float kStairInner = kPortSkin + 0.22f;
constexpr float kStairRun = 3.8f;
const float kStairDrop = kStairTop - (kFieldGround + 0.12f + 0.085f); // Its deck a hand off the pad, on its feet
const float kStairLength = std::sqrt(kStairRun * kStairRun + kStairDrop * kStairDrop);
const float kStairSlope = std::atan2(kStairDrop, kStairRun);
const float kStairSlide = (kPortSkin + 0.07f) - (kStairEdge - kStairLength);
// How tall its rails stand, from the line they fold about
constexpr float kStairRail = 0.95f;
// The legs
constexpr float kBelly = -kSlab - 0.4f;
constexpr float kPodDepth = 0.62f;
constexpr float kPodHalf = 0.42f;
constexpr float kPodLength = 1.75f;
constexpr float kPodBehind = 0.28f;
constexpr float kLegTop = kBelly - 0.3f;
constexpr float kStrut = 0.72f;
constexpr float kFootThick = 0.14f;
constexpr float kFootHalf = 0.38f;
// How far the piston runs out, to put the foot on the ground
const float kPiston = (kLegTop - (kFieldGround + 0.12f)) - kStrut - kFootThick;
const glm::vec2 kLegs[] = {{-2.6f, -10.4f}, {2.6f, -10.4f}, {-5.0f, 15.4f}, {5.0f, 15.4f}};
// How long each takes to come down or go up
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
    // A later kind's where its model has them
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

namespace
{
// What the gear's painted parts are built in, for PaintGear to find them by
constexpr glm::vec3 kGearPaint{0.3f, 0.31f, 0.33f};
constexpr glm::vec3 kGearTrim{0.30f, 0.31f, 0.36f};
constexpr glm::vec3 kGearStripe{0.72f, 0.55f, 0.1f};
} // namespace

ModelAsset ShipMap::GearStrutModel()
{
    // The strut, hanging from its hinge
    ModelAsset model;
    model.name = "gear_strut";
    const glm::vec3 metal{0.42f, 0.43f, 0.44f};
    const glm::vec3 dark{0.15f, 0.16f, 0.17f};
    HullCylinder(model, "strut_knuckle", {0.0f, 0.0f, 0.0f}, 0.24f, 0.7f, {0.0f, 0.0f, 90.0f}, dark, 0.8f);
    HullCylinder(model, "strut_body", {0.0f, -kStrut * 0.5f, 0.0f}, 0.26f, kStrut, {0.0f, 0.0f, 0.0f}, metal, 0.85f);
    HullCylinder(model, "strut_collar", {0.0f, -kStrut + 0.05f, 0.0f}, 0.31f, 0.1f, {0.0f, 0.0f, 0.0f}, dark, 0.8f);
    HullBox(model, "strut_ram", {-0.06f, -kStrut * 0.85f, 0.15f}, {0.06f, -0.05f, 0.25f}, dark, 0.45f, 0.8f);
    PaintedLikeHull(model);
    Stout(model);
    return model;
}

ModelAsset ShipMap::GearPistonModel()
{
    // The piston
    ModelAsset model;
    model.name = "gear_piston";
    HullCylinder(model, "piston", {0.0f, (kPiston + kGearTravel) * 0.5f + 0.02f, 0.0f}, 0.16f, kPiston + kGearTravel + 0.04f, {0.0f, 0.0f, 0.0f}, {0.7f, 0.71f, 0.72f}, 0.95f);
    Stout(model);
    return model;
}

ModelAsset ShipMap::GearFootModel()
{
    // The foot under the piston's end
    ModelAsset model;
    model.name = "gear_foot";
    const glm::vec3 dark{0.15f, 0.16f, 0.17f};
    HullCylinder(model, "foot_joint", {0.0f, -0.04f, 0.0f}, 0.22f, 0.12f, {0.0f, 0.0f, 0.0f}, dark, 0.8f);
    HullBox(model, "foot_pad", {-kFootHalf, -kFootThick, -kFootHalf}, {kFootHalf, -0.07f, kFootHalf}, dark, 0.7f, 0.6f);
    HullBox(model, "foot_rim", {-kFootHalf - 0.03f, -kFootThick - 0.01f, -kFootHalf - 0.03f}, {kFootHalf + 0.03f, -kFootThick + 0.03f, kFootHalf + 0.03f},
            kGearTrim, 0.6f, 0.7f);
    PaintedLikeHull(model);
    Stout(model);
    return model;
}

ModelAsset ShipMap::PodDoorModel(int side)
{
    ModelAsset model;
    model.name = "gear_door";
    const float across = side == 0 ? kPodHalf : -kPodHalf;
    HullBox(model, "door_panel", {std::min(0.0f, across), -0.04f, -kPodLength * 0.5f}, {std::max(0.0f, across), 0.0f, kPodLength * 0.5f},
            kGearPaint, 0.6f, 0.4f);
    HullBox(model, "door_stripe", {std::min(0.0f, across * 0.15f), -0.045f, -kPodLength * 0.5f}, {std::max(0.0f, across * 0.15f), -0.04f, kPodLength * 0.5f},
            kGearStripe, 0.7f, 0.0f);
    PaintedLikeHull(model);
    Stout(model);
    return model;
}

namespace
{
// Where along the pod its middle is, from the hinge
float PodMiddle(int leg)
{
    const float way = leg < ShipMap::LegCount() / 2 ? -1.0f : 1.0f;
    return way * (kPodLength * 0.5f - kPodBehind) * GearScale();
}

} // namespace

namespace
{
// Everything here made as for another kind of ship while it lasts
} // namespace

ModelAsset ShipMap::VisitorHull(const ShipKind& kind, const ShipHullLook& look)
{
    const AsKind as(kind);
    return HullModel(look, true);
}

ModelAsset ShipMap::VisitorLegs(const ShipKind& kind, const ShipHullLook& look, bool feet)
{
    const AsKind as(kind);
    ModelAsset legs;
    legs.name = "visitor_legs";
    const ModelAsset strut = GearStrutModel();
    const ModelAsset piston = GearPistonModel();
    ModelAsset foot = GearFootModel();
    for (ModelPart& part : foot.parts)
    {
        part.color = part.color == kGearTrim ? look.secondary : part.color;
    }
    for (int leg = 0; leg < LegCount(); ++leg)
    {
        const glm::vec3 hinge = GearHinge(leg);
        const glm::vec3 end = hinge - glm::vec3(0.0f, kStrut + kPiston, 0.0f);
        const auto add = [&](const ModelAsset& piece, const glm::vec3& at)
        {
            for (ModelPart part : piece.parts)
            {
                part.position += at;
                part.name += "_" + std::to_string(leg);
                legs.parts.push_back(std::move(part));
            }
        };
        if (feet)
        {
            add(piston, end);
            add(foot, end);
        }
        else
        {
            add(strut, hinge);
        }
    }
    return legs;
}

void ShipMap::PaintGear(Scene& scene)
{
    // The gear in the ship's paint, whatever it was built in
    for (int which = 0; which < 2; ++which)
    {
        for (int leg = 0; leg < LegCount(); ++leg)
        {
            m_feet[which][leg].Repaint(scene, kGearTrim, m_look.secondary);
            for (VehicleProp& door : m_podDoors[which][leg])
            {
                door.Repaint(scene, kGearPaint, m_look.primary);
                door.Repaint(scene, kGearStripe, m_look.accent);
            }
        }
    }
}

void ShipMap::GearHousings(ModelAsset& hull, const glm::vec3& shell)
{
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
        HullBox(hull, n + "_side_a", {hinge.x - podHalf - 0.07f, bottom, z0 - 0.07f}, {hinge.x - podHalf, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_side_b", {hinge.x + podHalf, bottom, z0 - 0.07f}, {hinge.x + podHalf + 0.07f, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_end_a", {hinge.x - podHalf, bottom, z0 - 0.07f}, {hinge.x + podHalf, kBelly + 0.02f, z0}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_end_b", {hinge.x - podHalf, bottom, z1}, {hinge.x + podHalf, kBelly + 0.02f, z1 + 0.07f}, shell, 0.3f, 0.4f);
        HullBox(hull, n + "_lining", {hinge.x - podHalf, kBelly - 0.02f, z0}, {hinge.x + podHalf, kBelly + 0.01f, z1}, lining);
    }
    // The pods painted like the rest of the hull
    for (ModelPart& part : hull.parts)
    {
        if (part.name.rfind("gear_pod", 0) == 0 && part.name.find("_lining") == std::string::npos)
        {
            part.surface = "helmet_composite";
            part.surfaceScale = 1.2f;
            part.surfaceOnThing = true;
            part.surfaceKeep = 0.0f;
            part.roughness = 0.6f;
        }
    }
}

namespace
{
// The stair's two edges along the ship, the door's forward side and its aft
const float kStairFrom = KestrelStation::kAirlockFrom - kStairWide;
const float kStairTo = KestrelStation::kAirlockTo + kStairWide;

// Which side of the stair a rail is on
float StairSide(int side)
{
    return side == 0 ? kStairFrom - 0.05f : kStairTo + 0.05f;
}

// A rail folded flat inwards across the stair (1) or standing (0)
glm::quat StairFold(int side, float folded)
{
    return glm::angleAxis((side == 0 ? 1.5707963f : -1.5707963f) * folded, glm::vec3(1.0f, 0.0f, 0.0f));
}

// Where the stanchions of a rail from x0 to x1 stand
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

// The frame of a piece of the stair from x0 to x1, level as built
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

// The lugs a rail from x0 to x1 is hinged on, from the stringer out to the line it folds about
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

// A rail from x0 to x1 along one side, standing, as it is built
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

// The landing's rail runs from its outer edge to a little short of the skin
constexpr float kLandingRailEnd = kPortSkin - 0.06f;

} // namespace

ModelAsset ShipMap::StairLandingModel()
{
    // The landing, out of the slot under the door, its inner end held in it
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
    PaintedLikeHull(model);
    return model;
}

ModelAsset ShipMap::StairPostModel(int side)
{
    // The landing's rail on one side, from its outer edge to the skin
    ModelAsset model;
    model.name = "stair_post";
    StairRail(model, side, kStairEdge, kLandingRailEnd);
    PaintedLikeHull(model);
    return model;
}

ModelAsset ShipMap::StairRailModel(int side)
{
    ModelAsset model;
    model.name = "stair_rail";
    StairRail(model, side, kStairEdge - kStairLength, kStairEdge);
    PaintedLikeHull(model);
    return model;
}

ModelAsset ShipMap::StairRampModel()
{
    // The ramp out from the landing's edge, level as built
    ModelAsset model;
    model.name = "stair_ramp";
    const glm::vec3 hazard{0.80f, 0.62f, 0.12f};
    const glm::vec3 rubber{0.06f, 0.06f, 0.065f};
    const float foot = kStairEdge - kStairLength;
    StairFrame(model, foot, kStairEdge, 0.5f, 0.18f);
    // A few broad grip strips set into the deck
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
    PaintedLikeHull(model);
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
    // The flap over the stair's slot, hinged along its foot
    ModelAsset model;
    model.name = "stair_flap";
    const float high = kStairSlotTop - kStairSlotLow - 0.006f;
    HullBox(model, "stair_flap", {0.005f, 0.011f, kStairSlotFrom + 0.014f}, {0.045f, high, kStairSlotTo - 0.014f}, paint, 0.55f, 0.55f);
    HullBox(model, "fx_stair_flap_stripe", {0.001f, high - 0.07f, kStairSlotFrom + 0.06f}, {0.006f, high - 0.03f, kStairSlotTo - 0.06f},
            {0.80f, 0.62f, 0.12f}, 0.6f, 0.3f);
    PaintedLikeHull(model);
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
    // The outpost's beacons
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
    // The first time where they are wanted at once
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
    // Round the rooms the stair is walked on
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
    if (!m_built)
    {
        return;
    }
    ShowFittings(scene, 0);
    ShowFittings(scene, 1);
}

void ShipMap::ShowFittings(Scene& scene, int which)
{
    // Wherever its ship is shown
    const VehicleProp& hull = which == 0 ? m_hull : m_stageHull;
    const CinePose ship = hull.Shown();
    const CinePose home = which == 0 ? Pose(glm::vec3(0.0f)) : CinePose{kStage, {1.0f, 0.0f, 0.0f, 0.0f}};
    // From the ship's own frame to where the ship is shown
    const glm::quat turn = ship.rotation * glm::inverse(home.rotation);
    const auto place = [&](const glm::vec3& local, const glm::quat& rotation)
    {
        const glm::vec3 atHome = home.Apply(local);
        return CinePose{ship.position + turn * (atHome - home.position), turn * home.rotation * rotation};
    };
    const bool hidden = hull.Hidden();
    // The legs, coming down
    const float t = m_gearDown[which];
    const float doors = Eased(t / 0.22f) * 1.8f;
    const float fold = (1.0f - Eased((t - 0.16f) / 0.5f)) * 1.5707963f;
    const float run = Eased((t - 0.62f) / 0.3f);
    const float settle = t > 0.9f ? 0.025f * std::sin((t - 0.9f) / 0.1f * 3.14159265f) * (1.0f - m_gearRising[which]) : 0.0f;
    const float extension = run * (kPiston + (which == 1 ? m_gearReach : 0.0f)) + settle;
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
        // The doors, either side of the pod's underside
        const float mid = PodMiddle(leg);
        for (int side = 0; side < 2; ++side)
        {
            const float edge = side == 0 ? -podHalf : podHalf;
            const glm::vec3 at = glm::vec3(hinge.x + edge, kBelly - kPodDepth, hinge.z + mid);
            m_podDoors[which][leg][side].SetHidden(scene, hidden);
            m_podDoors[which][leg][side].Show(scene, place(at, glm::angleAxis(side == 0 ? -doors : doors, glm::vec3(0.0f, 0.0f, 1.0f))));
        }
    }
    // The stair, coming out
    if (!g_kind->starter)
    {
        return; // A later kind has no stair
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
    // Each rail turned about the line along its foot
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
    return StarterRooms();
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

std::vector<ShipPanels::Piece> ShipMap::PanelsOf(const ShipLayout& layout, const ModelAsset& fittings)
{
    ShipPanels::Plan plan = RoomsToPanel(layout);
    for (const ShipLayout::Wall& wall : layout.Walls())
    {
        plan.walls.push_back({wall.min, wall.max});
    }
    return ShipPanels::Lay(plan, &fittings);
}

CinePose ShipMap::Fitting(const std::string& name)
{
    // Where the fittings' model has it, in the world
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
    // In the meeting room, behind the chairs, looking at the screens
    return Fitting("spawn_" + std::to_string(player % 8)).position;
}

float ShipMap::SpawnYaw() const
{
    // Facing the briefing screens from where the crew stand
    glm::vec3 spots{0.0f};
    for (uint8_t player = 0; player < 8; ++player)
    {
        spots += Spawn(player) / 8.0f;
    }
    float wide = 0.0f;
    const glm::vec3 faces = BriefingScreen(0, wide).position - spots;
    return std::atan2(faces.x, -faces.z);
}

void ShipMap::DimBriefing(float share)
{
    for (const int index : m_briefingLamps)
    {
        m_lights->TurnDown(index, share);
    }
}

void ShipMap::LightField(float sun, float dt)
{
    if (m_lights == nullptr || m_physics == nullptr || !m_fieldShown)
    {
        m_fieldLit = -1.0f;
        return;
    }
    if (m_fieldLampsOpen.size() != m_fieldLamps.size())
    {
        m_fieldLampsOpen.clear();
        for (const int index : m_fieldLamps)
        {
            const LevelLights::Light& lamp = m_lights->Lights()[static_cast<size_t>(index)];
            // Clear of its own fitting
            const glm::vec3 from = lamp.position + lamp.direction * 0.8f;
            m_fieldLampsOpen.push_back(!m_physics->RayCastStatic(from, {0.0f, 1.0f, 0.0f}, 40.0f));
        }
    }
    const float wanted = 1.0f - glm::smoothstep(0.4f, 0.9f, sun);
    m_fieldLit = m_fieldLit < 0.0f ? wanted : m_fieldLit + (wanted - m_fieldLit) * std::min(dt * 0.8f, 1.0f);
    for (size_t i = 0; i < m_fieldLamps.size(); ++i)
    {
        m_lights->TurnDown(m_fieldLamps[i], m_fieldLampsOpen[i] ? (m_fieldLit < 0.02f ? 0.0f : m_fieldLit) : 1.0f);
    }
}

CinePose ShipMap::LoadoutLocker() const
{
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

bool ShipMap::Enclosed(const glm::vec3& point, float margin)
{
    const glm::vec3 local = point - kOrigin;
    if (const ShipLayout* layout = LayoutOf(*g_kind))
    {
        // Its walls and roof with it
        const float over = margin + 0.3f;
        return std::any_of(layout->rooms.begin(), layout->rooms.end(), [&](const ShipLayout::Room& room)
                           { return glm::all(glm::greaterThan(local, room.min - glm::vec3(over, margin + 0.6f, over))) && glm::all(glm::lessThan(local, room.max + over)); });
    }
    // The first ship's skin (promise_hull.py): along it, half as wide as it is, its foot and its top
    static constexpr glm::vec4 kSkin[] = {{-20.75f, 1.9f, -0.1f, 0.5f}, {-20.1f, 2.75f, -0.4f, 0.85f}, {-19.4f, 3.35f, -0.65f, 1.74f}, {-18.4f, 3.75f, -0.9f, 3.0f},
                                          {-17.31f, 3.95f, -1.0f, 3.4f}, {0.6f, 3.95f, -1.0f, 3.4f},   {3.2f, 6.0f, -0.95f, 6.25f},   {19.8f, 6.0f, -0.95f, 6.25f},
                                          {21.8f, 3.95f, -1.0f, 3.4f},   {24.9f, 3.95f, -1.0f, 3.4f}};
    for (size_t i = 0; i + 1 < std::size(kSkin); ++i)
    {
        const float from = kSkin[i].x - (i == 0 ? margin : 0.0f);
        const float to = kSkin[i + 1].x + (i + 2 == std::size(kSkin) ? margin : 0.0f);
        if (local.z < from || local.z > to)
        {
            continue;
        }
        const glm::vec4 at = glm::mix(kSkin[i], kSkin[i + 1], std::clamp((local.z - kSkin[i].x) / (kSkin[i + 1].x - kSkin[i].x), 0.0f, 1.0f));
        return std::abs(local.x) < at.y + margin && local.y > at.z - margin && local.y < at.w + margin;
    }
    return false;
}

bool ShipMap::InDoorway(const glm::vec3& point)
{
    const glm::vec3 local = point - kOrigin;
    if (const ShipLayout* layout = LayoutOf(*g_kind))
    {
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
    // Inside: on the wall aft of the hatch, at hand height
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
    // A fitting faces along its +z, as it stands in the game
    const glm::vec3 faces = HatchControl(1).rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    return glm::normalize(glm::vec3(faces.x, 0.0f, faces.z) + glm::vec3(1e-6f, 0.0f, 0.0f));
}

void ShipMap::RoomBounds(glm::vec3& low, glm::vec3& high)
{
    low = {-9.0f, -2.5f, -26.0f};
    high = {9.0f, 11.0f, 36.0f};
    if (const ShipLayout* layout = LayoutOf(*g_kind))
    {
        for (const ShipLayout::Room& room : layout->rooms)
        {
            low = glm::min(low, room.min - glm::vec3(0.6f, 0.0f, 0.6f));
            high = glm::max(high, room.max + glm::vec3(0.6f));
        }
        low.y = -2.5f;
    }
    low += kOrigin;
    high += kOrigin;
}

bool ShipMap::WayFoot(glm::vec3& foot) const
{
    const ShipLayout* layout = LayoutOf(*g_kind);
    if (layout == nullptr || layout->ramps.empty() || m_ramps.empty())
    {
        return false;
    }
    const ShipLayout::Ramp& ramp = layout->ramps.front();
    foot = kOrigin + ramp.hinge + ramp.down * m_ramps.front().way.reach;
    foot.y = kOrigin.y + ramp.hinge.y + RampGround(ramp);
    return true;
}

float ShipMap::Under(const glm::vec2& at) const
{
    constexpr float kNone = 1000.0f;
    constexpr float kHighest = 9.0f;
    if (m_physics == nullptr || !m_hullBody.IsValid())
    {
        return kNone;
    }
    float from = 0.02f;
    while (from < kHighest)
    {
        const RayHit hit = m_physics->RayCastStatic(kOrigin + glm::vec3(at.x, KestrelStation::kSlabTop + from, at.y), {0.0f, 1.0f, 0.0f}, kHighest - from);
        if (!hit.hit)
        {
            break;
        }
        from += hit.distance;
        if (hit.body == m_hullBody)
        {
            return from;
        }
        // Something else under her
        from += 0.05f;
    }
    return kNone;
}

void ShipMap::MoveField(Scene& scene, const glm::vec3& off)
{
    CinePose at = Pose(glm::vec3(0.0f));
    at.position += off;
    if (m_field.Built() && m_field.Shown().position != at.position)
    {
        m_field.Show(scene, at);
        m_fieldDressing.Show(scene, at);
    }
    // What stands about in it is only there with it
    const bool away = glm::length(off) > 0.01f;
    if (m_lights != nullptr)
    {
        // Its lamps and its rooms' only light it where they hang
        m_lights->SetAway(kRoomCircuits, away ? kFieldCircuit + 1 : kRoomCircuits);
    }
    if (away != m_fieldAway)
    {
        m_fieldAway = away;
        m_fieldThings.SetHidden(scene, !m_fieldShown || away || (m_showingStage && !m_stageAtShip));
    }
}

void ShipMap::SetFieldHeld(Scene& scene, bool held)
{
    m_field.SetHeld(scene, held);
    m_fieldDressing.SetHeld(scene, held);
}

std::vector<glm::vec3> ShipMap::LiftJets(const Scene& scene) const
{
    std::vector<glm::vec3> out;
    for (const Exhaust::Jet& jet : Exhaust::Jets(scene, m_stageHull, "fx_lift_glow", {0.0f, -1.0f, 0.0f}))
    {
        out.push_back(jet.at);
    }
    return out;
}

CinePose ShipMap::Helm() const
{
    return Fitting("helm");
}

std::vector<ShipMap::Panel> ShipMap::Panels() const
{
    // Set into a console
    constexpr float kTilt = 25.0f;
    const auto flat = [](const glm::vec3& local, float yawDegrees, float high)
    {
        CinePose pose = Pose(local + glm::vec3(0.0f, high * 0.5f * std::sin(glm::radians(kTilt)), 0.0f), yawDegrees);
        pose.rotation = pose.rotation * glm::angleAxis(glm::radians(kTilt - 90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        return pose;
    };
    // Each where the fittings have it, at its own size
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
    // The navigation table behind the pilots' seats, its front aft
    return Fitting("console");
}

void ShipMap::LightBayDoors(Scene& scene, LevelLights& lights)
{
    // Open by how far a door has turned down from lying flat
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
    // On the starboard wall forward of the bench, over its desk
    return Fitting("terminal_screen");
}

CinePose ShipMap::BriefingScreen(int index, float& width) const
{
    // One screen between its two marks, its halves one over the other
    CinePose pose = Fitting("briefing_screen_0");
    pose.position = (pose.position + Fitting("briefing_screen_1").position) * 0.5f;
    width = kBriefingWide;
    pose.position += pose.rotation * glm::vec3(0.0f, (index == 0 ? 0.5f : -0.5f) * width * kBriefingAspect, 0.0f);
    return pose;
}

void ShipMap::ShowFor(Scene& scene, const glm::vec3& eye, bool title)
{
    if (!m_built)
    {
        return;
    }
    // Both outsides are to be seen however far off they go
    if (!m_hullsFar)
    {
        m_hullsFar = true;
        FarVisible(scene, m_hull);
        FarVisible(scene, m_stageHull);
        m_stageHull.SetNeverHidden(scene);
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
            prop->SetNeverHidden(scene);
        }
    }
    // Or the stage where the ship stands, taking off or setting down
    // (whoever is still aboard sees the ship's own insides, not the outside's hull drawn through them)
    const float toStage = glm::distance(eye, kStage);
    const bool stage = m_stageAtShip ? !Aboard(eye) : toStage < kStageReach * 1.5f && toStage < glm::distance(eye, kOrigin);
    if (m_showSet && stage == m_showingStage && title == m_showingTitle)
    {
        return;
    }
    m_showSet = true;
    m_showingStage = stage;
    m_showingTitle = title;
    // Looking at the stage
    m_stageHull.SetHidden(scene, !stage || title);
    m_hull.SetHidden(scene, stage);
    m_panes.SetHidden(scene, stage);
    if (m_field.Built())
    {
        m_field.SetHidden(scene, !m_fieldShown || (stage && !m_stageAtShip));
        m_fieldDressing.SetHidden(scene, !m_fieldShown || (stage && !m_stageAtShip));
        m_fieldThings.SetHidden(scene, !m_fieldShown || m_fieldAway || (stage && !m_stageAtShip));
    }
    if (m_hatch.Built())
    {
        m_hatch.SetHidden(scene, stage);
    }
    for (RampDoor& door : m_ramps)
    {
        door.shown = false;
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
    // Nothing streaming past and nothing to put away
    if (speed <= 0.0f && !m_dustShown)
    {
        return;
    }
    // Round the ship, never inside it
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
    // A frame along the ship, bow first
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
            // Across the ship only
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
        const MeshHandle mesh = meshes.Upload(Primitives::Box({0.075f, 0.075f, kDustLength}), "ship_dust");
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
    const bool show = speed > 0.0f && !m_showingStage;
    if (show != m_dustShown)
    {
        m_dustShown = show;
        for (Speck& speck : m_dust)
        {
            if (MeshRenderer* renderer = scene.GetMeshRenderer(speck.entity))
            {
                renderer->visible = show;
            }
        }
    }
    if (!show)
    {
        return;
    }
    // The ship goes forward
    const glm::quat lie = glm::rotation(glm::vec3(0.0f, 0.0f, -1.0f), along);
    const float streak = std::clamp(speed * 0.05f, 0.08f, kDustLength * 1.5f) / kDustLength;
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
    Exhaust::Light(scene, m_hull, "fx_engine_glow", m_burn);
    Exhaust::Light(scene, m_stageHull, "fx_engine_glow", m_burn);
}

void ShipMap::SetLift(Scene& scene, float lift)
{
    m_lift = std::clamp(lift, 0.0f, 1.0f);
    Exhaust::Light(scene, m_hull, "fx_lift_glow", m_lift);
    Exhaust::Light(scene, m_stageHull, "fx_lift_glow", m_lift);
}

void ShipMap::Plumes(const Scene& scene, double seconds, float air, const glm::vec3& smoke, float ground, std::vector<Sprite>& sprites) const
{
    Exhaust::Look look;
    look.air = air;
    look.smoke = smoke;
    look.ground = ground;
    for (const VehicleProp* hull : {&m_hull, &m_stageHull})
    {
        if (hull->Hidden())
        {
            continue;
        }
        if (m_burn > 0.02f)
        {
            for (const Exhaust::Jet& jet : Exhaust::Jets(scene, *hull, "fx_engine_glow", {0.0f, 0.0f, 1.0f}))
            {
                Exhaust::Plume(jet, look, m_burn, seconds, sprites);
            }
        }
        if (m_lift > 0.02f)
        {
            for (const Exhaust::Jet& jet : Exhaust::Jets(scene, *hull, "fx_lift_glow", {0.0f, -1.0f, 0.0f}))
            {
                Exhaust::Plume(jet, look, m_lift, seconds, sprites);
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
    anchors["hangar"] = Fitting("anchor_hangar");
    anchors["ship_shuttle_home"] = m_shuttle.Home();
    anchors["cockpit"] = Fitting("anchor_cockpit");
    anchors["briefing"] = Fitting("anchor_briefing");
    anchors["engines"] = g_kind->starter ? Pose({0.0f, 1.3f, kStern + 6.0f}) : Fitting("anchor_engines");
    {
        // The middle of all her drives' nozzles
        glm::vec3 nozzles{0.0f};
        float count = 0.0f;
        for (const ModelPart& part : m_hull.Model()->parts)
        {
            if (part.name.find("fx_engine_glow") != std::string::npos && !part.mesh.vertices.empty())
            {
                nozzles += glm::vec3(part.LocalMatrix() * glm::vec4(part.mesh.vertices.front().position, 1.0f));
                count += 1.0f;
            }
        }
        anchors["stern"] = Pose(count > 0.0f ? nozzles / count : glm::vec3(0.0f, 1.3f, kStern));
    }
    anchors["stage"] = {m_stageAtShip ? kOrigin : kStage, {1.0f, 0.0f, 0.0f, 0.0f}};
}

namespace
{
// Built about somewhere else than where the crew's own ship is, while it lasts
struct AsAt
{
    explicit AsAt(const glm::vec3& at) : was(g_origin) { g_origin = at; }
    ~AsAt() { g_origin = was; }
    AsAt(const AsAt&) = delete;
    AsAt& operator=(const AsAt&) = delete;
    glm::vec3 was;
};

struct AdriftPaint
{
    glm::vec3 primary;
    glm::vec3 secondary;
    glm::vec3 accent;
};
constexpr AdriftPaint kAdriftPaints[] = {
    {{0.36f, 0.35f, 0.33f}, {0.11f, 0.11f, 0.11f}, {0.45f, 0.13f, 0.08f}}, {{0.17f, 0.22f, 0.26f}, {0.09f, 0.1f, 0.11f}, {0.6f, 0.56f, 0.48f}},
    {{0.34f, 0.27f, 0.14f}, {0.1f, 0.09f, 0.08f}, {0.13f, 0.13f, 0.14f}},  {{0.17f, 0.22f, 0.17f}, {0.08f, 0.09f, 0.08f}, {0.58f, 0.41f, 0.12f}},
    {{0.28f, 0.13f, 0.1f}, {0.09f, 0.08f, 0.08f}, {0.5f, 0.48f, 0.45f}},
};
constexpr const char* kAdriftModules[] = {"", "armoury", "cargo", "drive", "lab", "medbay", "quarters", "sensors", "workshop"};
// Her hull's corners, by kind
struct AdriftSize
{
    glm::vec3 low;
    glm::vec3 high;
};
constexpr AdriftSize kAdriftSizes[] = {
    {{-8.9f, -1.6f, -20.9f}, {9.0f, 8.4f, 31.8f}},   {{-8.5f, -1.6f, -21.2f}, {8.5f, 8.5f, 30.6f}},   {{-7.7f, -1.6f, -20.5f}, {7.7f, 8.1f, 31.3f}},
    {{-16.0f, -1.6f, -16.7f}, {16.0f, 10.0f, 31.2f}}, {{-13.5f, -1.6f, -21.7f}, {13.5f, 11.1f, 36.4f}},
};

struct Rolls
{
    uint64_t state = 0;
    float Unit()
    {
        state += 0x9E3779B97F4A7C15ull;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return static_cast<float>((z ^ (z >> 31)) >> 40) / static_cast<float>(1u << 24);
    }
    size_t Pick(size_t count) { return std::min(static_cast<size_t>(Unit() * static_cast<float>(count)), count - 1); }
};

// The first ship's doorways, as BuildStructure leaves them
std::vector<AABB> StarterDoors()
{
    std::vector<AABB> doors;
    const auto across = [&](float z) { doors.push_back({{-kDoorHalf, 0.0f, z - kWallT}, {kDoorHalf, kDoorTop, z + kWallT}}); };
    across(kOpsFront);
    across(kCrewFront);
    across(kBayFront - kWallT * 0.5f);
    across(kBayBack + kWallT * 0.5f);
    for (const Opening& gap : {kBunksDoor, kGalleyDoor})
    {
        doors.push_back({{-kCorridor - kPartition, 0.0f, gap.from}, {-kCorridor, kDoorTop, gap.to}});
    }
    doors.push_back({{kCorridor, 0.0f, kGearDoor.from}, {kCorridor + kPartition, kDoorTop, kGearDoor.to}});
    doors.push_back({{-kHalf - kWallT, 0.0f, KestrelStation::kAirlockFrom}, {-kHalf, kDoorTop, KestrelStation::kAirlockTo}});
    return doors;
}

bool Meets(const AABB& a, const AABB& b)
{
    return glm::all(glm::lessThan(a.min, b.max)) && glm::all(glm::lessThan(b.min, a.max));
}

glm::vec3 FacingOf(float yaw)
{
    return {-std::sin(yaw), 0.0f, -std::cos(yaw)};
}
} // namespace

AdriftPlan AdriftPlan::Of(int kind, uint32_t seed, bool crashed)
{
    AdriftPlan plan;
    plan.seed = seed;
    plan.kind = std::clamp(kind, 0, static_cast<int>(std::size(kShipKinds)) - 1);
    const ShipKind& ship = kShipKinds[plan.kind];
    Rolls rolls{0xAD217F5ull * (static_cast<uint64_t>(seed) + 1u)};
    const AdriftPaint& paint = kAdriftPaints[rolls.Pick(std::size(kAdriftPaints))];
    plan.look.primary = paint.primary;
    plan.look.secondary = paint.secondary;
    plan.look.accent = paint.accent;
    plan.look.pattern = static_cast<int>(rolls.Pick(static_cast<size_t>(HullPattern::kCount)));
    for (int slot = 0; slot < ship.slots; ++slot)
    {
        plan.look.modules.emplace_back(kAdriftModules[rolls.Pick(std::size(kAdriftModules))]);
    }
    plan.low = kAdriftSizes[plan.kind].low;
    plan.high = kAdriftSizes[plan.kind].high;

    plan.holes.push_back({-kDoorsHalfX, kDoorsFront, kDoorsHalfX, kDoorsBack});
    // What is in the way: what is fitted, the stairs, the holes in the decks
    std::vector<AABB> taken;
    std::vector<AABB> doors;
    std::vector<AABB> windows;
    const ShipLayout* layout = LayoutOf(ship);
    for (const ModelPart& from : ShipModel(ship.interiorModel)->parts)
    {
        std::string name = from.name;
        if (name.find("solid_") == std::string::npos || from.shape != PartShape::Mesh || from.mesh.vertices.empty() || !ShownForLook(name, plan.look))
        {
            continue;
        }
        taken.push_back(from.mesh.ComputeBounds());
    }
    if (layout == nullptr)
    {
        const std::vector<glm::vec4> starter = StarterRooms();
        constexpr const char* kNames[] = {"cockpit", "ops", "corridor", "bunks", "galley", "loadout", "bay", "engines"};
        for (size_t k = 0; k < starter.size(); ++k)
        {
            const glm::vec4& r = starter[k];
            plan.rooms.push_back({kNames[k], {r.x, 0.0f, r.y}, {r.z, k == 6 ? kBayTop : kTop, r.w}, k == 6 || k == 1});
        }
        doors = StarterDoors();
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = side * (kHalf + kWallT * 0.5f);
            windows.push_back({{x - 0.3f, kSideWindow.bottom, kSideWindow.from}, {x + 0.3f, kSideWindow.top, kSideWindow.to}});
        }
        for (const Opening& porthole : kPortholes)
        {
            windows.push_back({{-kHalf - 0.3f, porthole.bottom, porthole.from}, {-kHalf + 0.2f, porthole.top, porthole.to}});
        }
    }
    else
    {
        for (const ShipLayout::Room& room : layout->rooms)
        {
            Room made{room.name, room.min, room.max, room.bay};
            for (const ShipLayout::Ramp& ramp : layout->ramps)
            {
                const glm::vec3 over = (ramp.min + ramp.max) * 0.5f + glm::vec3(0.0f, 1.0f, 0.0f);
                made.open = made.open || (glm::all(glm::greaterThan(over, room.min)) && glm::all(glm::lessThan(over, room.max)));
            }
            plan.rooms.push_back(made);
        }
        const auto boxes = [](const std::vector<ShipLayout::Box>& from, std::vector<AABB>& to, const glm::vec3& more)
        {
            for (const ShipLayout::Box& box : from)
            {
                to.push_back({box.min - more, box.max + more});
            }
        };
        boxes(layout->doors, doors, glm::vec3(0.0f));
        boxes(layout->windows, windows, glm::vec3(0.1f));
        boxes(layout->wells, taken, glm::vec3(0.3f, 1.0f, 0.3f));
        for (const ShipLayout::Ramp& ramp : layout->ramps)
        {
            taken.push_back({ramp.min - glm::vec3(0.4f), ramp.max + glm::vec3(0.4f, 2.0f, 0.4f)});
            plan.holes.push_back({ramp.min.x, ramp.min.z, ramp.max.x, ramp.max.z});
        }
        for (const ShipPanels::Box& stair : RoomsToPanel(*layout).clear)
        {
            taken.push_back({stair.min, stair.max});
        }
    }
    // Nobody to be kept out of a doorway
    std::vector<AABB> ways;
    for (const AABB& door : doors)
    {
        const bool alongX = door.max.x - door.min.x > door.max.z - door.min.z;
        const glm::vec3 more = alongX ? glm::vec3(0.1f, 0.0f, 0.95f) : glm::vec3(0.95f, 0.0f, 0.1f);
        ways.push_back({door.min - more, door.max + more});
    }
    const auto free = [&](const AABB& box, bool window)
    {
        const auto meets = [&](const AABB& other) { return Meets(box, other); };
        return std::none_of(taken.begin(), taken.end(), meets) && std::none_of(ways.begin(), ways.end(), meets) && !(window && std::any_of(windows.begin(), windows.end(), meets));
    };

    // The rooms in some order, those kept for it before the others
    const auto ordered = [&](std::initializer_list<const char*> first)
    {
        std::vector<std::pair<float, int>> order;
        for (size_t k = 0; k < plan.rooms.size(); ++k)
        {
            const Room& room = plan.rooms[k];
            const bool wanted = std::any_of(first.begin(), first.end(), [&](const char* name) { return room.name == name; });
            const float draw = rolls.Unit();
            if (!room.open)
            {
                order.emplace_back((wanted ? 0.0f : 10.0f) + draw, static_cast<int>(k));
            }
        }
        std::sort(order.begin(), order.end());
        return order;
    };
    constexpr float kHalfWide = 0.6f;
    constexpr float kHalfDeep = 0.4f;
    for (const auto& [rank, index] : ordered({"cockpit", "bridge", "flight", "hall", "aft_hall", "briefing"}))
    {
        const Room& room = plan.rooms[static_cast<size_t>(index)];
        float best = 1.0e9f;
        for (int turn = 0; turn < 4; ++turn)
        {
            const float yaw = static_cast<float>(turn) * glm::half_pi<float>();
            const glm::vec3 front = FacingOf(yaw);
            const glm::vec3 side{front.z, 0.0f, -front.x};
            for (float x = room.low.x + 0.5f; x < room.high.x - 0.45f; x += 0.1f)
            {
                for (float z = room.low.z + 0.5f; z < room.high.z - 0.45f; z += 0.1f)
                {
                    const glm::vec3 at{x, room.low.y, z};
                    const glm::vec3 stand = glm::abs(side) * kHalfWide + glm::abs(front) * kHalfDeep;
                    const AABB box{at - stand + glm::vec3(0.0f, 0.05f, 0.0f), at + stand + glm::vec3(0.0f, 1.5f, 0.0f)};
                    // Somebody stood at it
                    const glm::vec3 before = at + front * (kHalfDeep + 0.45f);
                    const glm::vec3 body = glm::abs(side) * 0.4f + glm::abs(front) * 0.42f;
                    const AABB crew{before - body + glm::vec3(0.0f, 0.05f, 0.0f), before + body + glm::vec3(0.0f, 1.9f, 0.0f)};
                    const auto within = [&](const AABB& b) { return b.min.x > room.low.x + 0.1f && b.max.x < room.high.x - 0.1f && b.min.z > room.low.z + 0.1f && b.max.z < room.high.z - 0.1f; };
                    if (!within(box) || !within(crew) || !free(box, true) || std::any_of(taken.begin(), taken.end(), [&](const AABB& other) { return Meets(crew, other); }))
                    {
                        continue;
                    }
                    // Its back to a wall, as near as there is room for
                    const glm::vec3 back = at - front * kHalfDeep;
                    const float gap = std::abs(front.x) > 0.5f ? (front.x > 0.0f ? back.x - room.low.x : room.high.x - back.x) : (front.z > 0.0f ? back.z - room.low.z : room.high.z - back.z);
                    const float score = gap + 0.25f * rolls.Unit();
                    if (score < best)
                    {
                        best = score;
                        plan.deskRoom = index;
                        plan.desk = at;
                        plan.deskYaw = yaw;
                    }
                }
            }
        }
        if (plan.deskRoom >= 0)
        {
            const glm::vec3 wide{0.7f, 0.0f, 0.7f};
            taken.push_back({plan.desk - wide, plan.desk + wide + glm::vec3(0.0f, 1.6f, 0.0f)});
            break;
        }
    }
    for (const auto& [rank, index] : ordered({"engines", "ready", "loadout"}))
    {
        const Room& room = plan.rooms[static_cast<size_t>(index)];
        std::vector<std::pair<glm::vec3, float>> spots;
        for (int turn = 0; turn < 4 && index != plan.deskRoom; ++turn)
        {
            const float yaw = static_cast<float>(turn) * glm::half_pi<float>();
            const glm::vec3 front = FacingOf(yaw);
            const bool acrossX = std::abs(front.z) > 0.5f;
            const float from = acrossX ? room.low.x : room.low.z;
            const float to = acrossX ? room.high.x : room.high.z;
            for (float along = from + 0.6f; along < to - 0.6f; along += 0.1f)
            {
                glm::vec3 wall = acrossX ? glm::vec3(along, room.low.y, front.z > 0.0f ? room.low.z : room.high.z) : glm::vec3(front.x > 0.0f ? room.low.x : room.high.x, room.low.y, along);
                const glm::vec3 half = acrossX ? glm::vec3(0.4f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 0.4f);
                const glm::vec3 out = front * 0.25f;
                const AABB box{glm::min(wall, wall + out) - half - glm::abs(front) * 0.05f + glm::vec3(0.0f, 0.7f, 0.0f), glm::max(wall, wall + out) + half + glm::abs(front) * 0.05f + glm::vec3(0.0f, 1.75f, 0.0f)};
                const glm::vec3 reach = front * 0.95f;
                const AABB crew{glm::min(wall + out, wall + reach) - half * 0.8f + glm::vec3(0.0f, 0.1f, 0.0f), glm::max(wall + out, wall + reach) + half * 0.8f + glm::vec3(0.0f, 1.9f, 0.0f)};
                if (free(box, true) && std::none_of(taken.begin(), taken.end(), [&](const AABB& other) { return Meets(crew, other); }))
                {
                    spots.emplace_back(wall, yaw);
                }
            }
        }
        if (!spots.empty())
        {
            const auto& [wall, yaw] = spots[rolls.Pick(spots.size())];
            plan.boardRoom = index;
            plan.board = wall;
            plan.boardYaw = yaw;
            break;
        }
    }
    // Torn open in one of her sides, on her main deck, nothing against the wall there
    if (crashed)
    {
        const float become = rolls.Unit();
        plan.condition = become < 0.3f ? Condition::Recent : become < 0.7f ? Condition::Old : Condition::PickedOver;
        for (const ModelSocket& socket : ShipModel(ship.interiorModel)->sockets)
        {
            if (socket.name == "locker" || socket.name.starts_with("ammo_"))
            {
                taken.push_back({socket.position - glm::vec3(0.6f, 0.2f, 0.6f), socket.position + glm::vec3(0.6f, 2.2f, 0.6f)});
            }
        }
        if (plan.boardRoom >= 0)
        {
            taken.push_back({plan.board - glm::vec3(0.6f, 0.0f, 0.6f), plan.board + glm::vec3(0.6f, 2.0f, 0.6f)});
        }
        float best = 1.0e9f;
        for (size_t k = 0; k < plan.rooms.size(); ++k)
        {
            const Room& room = plan.rooms[k];
            if (std::abs(room.low.y) > 0.05f)
            {
                continue;
            }
            for (const float side : {-1.0f, 1.0f})
            {
                const float wall = side > 0.0f ? room.high.x : room.low.x;
                const float gap = std::max(side > 0.0f ? plan.high.x - wall : wall - plan.low.x, 0.3f);
                for (float z = room.low.z + Breach::kHalfWide + 0.15f; z < room.high.z - Breach::kHalfWide - 0.1f; z += 0.2f)
                {
                    const AABB inside{{std::min(wall, wall - side * 0.9f), 0.05f, z - Breach::kHalfWide}, {std::max(wall, wall - side * 0.9f), Breach::kHigh, z + Breach::kHalfWide}};
                    const AABB through{{std::min(wall + side * 0.05f, wall + side * 30.0f), 0.05f, z - Breach::kHalfWide}, {std::max(wall + side * 0.05f, wall + side * 30.0f), Breach::kHigh, z + Breach::kHalfWide}};
                    const auto beyond = [&](const Room& other) { return Meets(through, {other.low, other.high}); };
                    if (!free(inside, true) || std::any_of(plan.rooms.begin(), plan.rooms.end(), beyond))
                    {
                        continue;
                    }
                    const float score = gap + 1.2f * rolls.Unit();
                    if (score < best)
                    {
                        best = score;
                        plan.breach = {static_cast<int>(k), side, {wall, 0.0f, z}, gap};
                    }
                }
            }
        }
        if (plan.breach.room >= 0)
        {
            const glm::vec3 before = plan.breach.at - glm::vec3(plan.breach.side, 0.0f, 0.0f);
            taken.push_back({glm::min(before, plan.breach.at) - glm::vec3(0.0f, 0.0f, 1.4f), glm::max(before, plan.breach.at) + glm::vec3(0.0f, 2.0f, 1.4f)});
        }
    }
    for (int attempt = 0; attempt < 400 && plan.clear.size() < 14; ++attempt)
    {
        const Room& room = plan.rooms[rolls.Pick(plan.rooms.size())];
        const glm::vec3 at{glm::mix(room.low.x + 0.5f, room.high.x - 0.5f, rolls.Unit()), room.low.y, glm::mix(room.low.z + 0.5f, room.high.z - 0.5f, rolls.Unit())};
        const bool hole = room.name == "bay" && std::abs(at.x) < kDoorsHalfX + 0.4f && at.z > kDoorsFront - 0.4f && at.z < kDoorsBack + 0.4f;
        const bool alone = std::none_of(plan.clear.begin(), plan.clear.end(), [&](const glm::vec3& other) { return glm::distance(other, at) < 1.5f; });
        if (alone && !hole && free({at + glm::vec3(-0.3f, 0.05f, -0.3f), at + glm::vec3(0.3f, 0.8f, 0.3f)}, false))
        {
            plan.clear.push_back(at);
        }
    }
    return plan;
}

ModelAsset AdriftPlan::Hull() const
{
    ModelAsset hull = ShipMap::VisitorHull(kShipKinds[kind], look);
    std::erase_if(hull.parts, [](const ModelPart& part) { return part.name.starts_with("fx_engine_glow") || part.name.starts_with("fx_lift_glow") || part.name.find("lettering") != std::string::npos; });
    return hull;
}

namespace
{
// Torn through every piece of a model standing at `at`
void TearModel(ModelAsset& model, const HullTear& tear, const glm::vec3& at)
{
    for (ModelPart& part : model.parts)
    {
        const glm::mat4 where = glm::translate(glm::mat4(1.0f), at) * model.PartMatrixAt(part, nullptr, 0.0f);
        MeshData mesh = model.BuildPartMesh(part);
        AABB box;
        for (const MeshVertex& vertex : mesh.vertices)
        {
            box.Expand(glm::vec3(where * glm::vec4(vertex.position, 1.0f)));
        }
        if (part.visible && !mesh.vertices.empty() && tear.Touches(box))
        {
            part.mesh = tear.Without(mesh, where);
            part.shape = PartShape::Mesh;
            part.size = glm::vec3(1.0f);
        }
    }
}

ModelAsset AdriftHull(const AdriftPlan& plan)
{
    ModelAsset hull = ShipMap::HullModel(plan.look);
    std::erase_if(hull.parts, [](const ModelPart& part) { return part.name.starts_with("fx_engine_glow") || part.name.starts_with("fx_lift_glow") || part.name.find("lettering") != std::string::npos; });
    return hull;
}
} // namespace

std::vector<MeshData> AdriftPlan::Torn(const std::vector<float>& across, uint32_t from) const
{
    ShipMap::ReadModels();
    const AsKind as(kShipKinds[kind]);
    const ModelAsset hull = AdriftHull(*this);
    // Her skin in one, in its own colours
    MeshData skin;
    for (const ModelPart& part : hull.parts)
    {
        if (!part.visible || part.glass > 0.0f || part.name.starts_with("fx_"))
        {
            continue;
        }
        MeshData piece = hull.BuildPartMesh(part);
        for (MeshVertex& vertex : piece.vertices)
        {
            vertex.color = glm::packUnorm4x8(glm::unpackUnorm4x8(vertex.color) * glm::vec4(glm::clamp(part.color, 0.0f, 1.0f), 1.0f));
        }
        skin.Append(piece, hull.PartMatrixAt(part, nullptr, 0.0f));
    }
    return TornOff(skin, across, from);
}

std::vector<MeshData> TornOff(const MeshData& skin, const std::vector<float>& across, uint32_t from)
{
    const auto areaOf = [](const MeshData& mesh, size_t t)
    {
        const glm::vec3& a = mesh.vertices[mesh.indices[t]].position;
        return glm::cross(mesh.vertices[mesh.indices[t + 1]].position - a, mesh.vertices[mesh.indices[t + 2]].position - a) * 0.5f;
    };
    std::vector<size_t> broad;
    for (size_t t = 0; t + 2 < skin.indices.size(); t += 3)
    {
        if (glm::length(areaOf(skin, t)) > 0.05f)
        {
            broad.push_back(t);
        }
    }
    std::vector<MeshData> torn;
    Rolls rolls{0x70A5ull * (static_cast<uint64_t>(from) + 1u)};
    for (const float wide : across)
    {
        MeshData best;
        float most = 0.0f;
        for (int attempt = 0; attempt < 7 && !broad.empty(); ++attempt)
        {
            const size_t t = broad[rolls.Pick(broad.size())];
            HullTear tear;
            tear.out = glm::normalize(areaOf(skin, t));
            tear.up = std::abs(tear.out.z) < 0.9f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            tear.along = glm::normalize(glm::cross(tear.up, tear.out));
            tear.up = glm::cross(tear.out, tear.along);
            tear.at = (skin.vertices[skin.indices[t]].position + skin.vertices[skin.indices[t + 1]].position + skin.vertices[skin.indices[t + 2]].position) / 3.0f;
            const glm::vec2 half{wide * 0.5f, wide * (0.26f + 0.16f * rolls.Unit())};
            tear.edge = HullTear::Ragged(half, half.y, 16, 0.45f, from * 31u + static_cast<uint32_t>(attempt));
            tear.from = -0.12f * wide;
            tear.to = 0.1f * wide;
            MeshData piece = tear.Within(skin, glm::mat4(1.0f));
            float area = 0.0f;
            for (size_t k = 0; k + 2 < piece.indices.size(); k += 3)
            {
                area += std::max(glm::dot(areaOf(piece, k), tear.out), 0.0f);
            }
            if (area <= most)
            {
                continue;
            }
            most = area;
            for (MeshVertex& vertex : piece.vertices)
            {
                const auto own = [&](const glm::vec3& v) { return glm::vec3(glm::dot(v, tear.along), glm::dot(v, tear.out), -glm::dot(v, tear.up)); };
                vertex.position = own(vertex.position - tear.at);
                vertex.normal = own(vertex.normal);
            }
            // Its back, bare
            const auto base = static_cast<uint32_t>(piece.vertices.size());
            const size_t corners = piece.indices.size();
            for (uint32_t i = 0; i < base; ++i)
            {
                MeshVertex back = piece.vertices[i];
                back.position -= back.normal * 0.03f;
                back.normal = -back.normal;
                back.color = glm::packUnorm4x8(glm::vec4(0.055f, 0.052f, 0.05f, 1.0f));
                piece.vertices.push_back(back);
            }
            for (size_t k = 0; k + 2 < corners; k += 3)
            {
                piece.indices.insert(piece.indices.end(), {base + piece.indices[k], base + piece.indices[k + 2], base + piece.indices[k + 1]});
            }
            best = std::move(piece);
        }
        from = from * 1664525u + 1013904223u;
        torn.push_back(std::move(best));
    }
    return torn;
}

namespace
{
// Every screen a ship has, where her fittings' model marks it, with nothing on it
struct DeadScreen
{
    CinePose at;
    glm::vec2 size{1.0f};
    ScreenHousingStyle style;
};
std::vector<DeadScreen> ScreensOf(const ModelAsset& rooms)
{
    const auto find = [&](const char* name, CinePose& at)
    {
        for (const ModelSocket& socket : rooms.sockets)
        {
            if (socket.name == name)
            {
                at = {socket.position, socket.Rotation()};
                return true;
            }
        }
        return false;
    };
    const glm::vec3 across{1.0f, 0.0f, 0.0f};
    std::vector<DeadScreen> screens;
    CinePose at;
    CinePose other;
    if (find("briefing_screen_0", at) && find("briefing_screen_1", other))
    {
        at.position = (at.position + other.position) * 0.5f;
        screens.push_back({at, {ShipMap::kBriefingWide, 2.0f * ShipMap::kBriefingWide * ShipMap::kBriefingAspect}, {0.06f, 0.085f, 0.045f, false}});
    }
    if (find("terminal_screen", at))
    {
        at.position += at.rotation * glm::vec3(0.0f, 0.0f, 0.027f);
        screens.push_back({at, {ShipMap::kTerminalWide, ShipMap::kTerminalHigh}, {0.05f, 0.07f, 0.04f, false}});
    }
    if (find("loadout_screen", at))
    {
        screens.push_back({at, {1.1f, 0.62f}, {0.04f, 0.06f, 0.012f, false}});
    }
    if (find("console", at))
    {
        at.position.y += 1.068f;
        at.rotation = at.rotation * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-glm::half_pi<float>(), across);
        screens.push_back({at, {1.04f, 0.46f}, {0.03f, 0.03f, 0.03f, false}});
    }
    for (const auto& [name, size] : {std::pair{"panel_nav", glm::vec2(0.82f, 0.46f)}, std::pair{"panel_comms", glm::vec2(0.82f, 0.46f)}, std::pair{"panel_bay", glm::vec2(1.2f, 0.72f)}})
    {
        if (find(name, at))
        {
            const bool flat = std::abs((at.rotation * glm::vec3(0.0f, 0.0f, 1.0f)).y) > 0.7f;
            screens.push_back({at, size, flat ? ScreenHousingStyle{0.035f, 0.05f, 0.03f + size.y * 0.42f, false} : ScreenHousingStyle{0.045f, 0.065f, 0.04f, false}});
        }
    }
    if (find("helm", at))
    {
        constexpr float kTilt = 25.0f;
        constexpr float kHigh = 0.21f;
        at.position.y += 0.017f + kHigh * std::sin(glm::radians(kTilt));
        at.rotation = at.rotation * glm::angleAxis(glm::radians(kTilt - 90.0f), across);
        screens.push_back({at, {1.12f, 2.0f * kHigh}, {0.035f, 0.05f, 0.03f + kHigh * 0.84f, false}});
    }
    return screens;
}

// The doors under her bay, shut or hanging open
ModelAsset BayDoorsOf(bool open)
{
    const std::shared_ptr<ModelAsset> doors = Vehicles::Load("hangar_doors");
    ModelAsset model = *doors;
    for (ModelPart& part : model.parts)
    {
        if (open && part.name.starts_with("fx_hinge_"))
        {
            part.rotation.z = part.name == "fx_hinge_left" ? -88.0f : 88.0f;
        }
    }
    return model;
}
} // namespace

void ShipAdrift::Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, const AdriftPlan& plan, const glm::vec3& at, const glm::quat& turn, uint32_t group, bool dead, int circuit, const std::vector<glm::vec4>& burnt)
{
    Clear(scene, physics);
    m_library = &meshes;
    const ShipKind& kind = kShipKinds[plan.kind];
    ShipMap::ReadModels();
    const AsKind as(kind);
    const AsAt there(at);
    const ShipLayout* layout = LayoutOf(kind);
    const std::shared_ptr<const ModelAsset> rooms = ShipModel(kind.interiorModel);
    const CinePose home{at, turn};
    // From her own frame, turned, into the world
    const auto facing = [&](float yaw)
    {
        const glm::vec3 front = turn * FacingOf(yaw);
        return std::atan2(-front.x, -front.z);
    };
    const auto lean = [&](float yaw)
    {
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        return turn * glm::angleAxis(yaw, up) * glm::angleAxis(-facing(yaw), up);
    };
    // What is on her goes with her where she lies over
    const bool leans = std::abs(turn.w) < 0.99999f;
    const auto laid = [leans](ModelAsset& model)
    {
        for (ModelPart& part : model.parts)
        {
            part.surfaceOnThing = part.surfaceOnThing || leans;
        }
    };
    ModelAsset hull = AdriftHull(plan);
    HullTear tear;
    std::vector<float> reach;
    const bool torn = plan.breach.room >= 0;
    if (torn)
    {
        // Its foot at the deck, from inside the wall out past her skin
        constexpr float kMiddle = 1.15f;
        tear.at = at + plan.breach.at + glm::vec3(-0.03f * plan.breach.side, kMiddle, 0.0f);
        tear.along = {0.0f, 0.0f, -plan.breach.side};
        tear.out = {plan.breach.side, 0.0f, 0.0f};
        tear.edge = HullTear::Ragged({AdriftPlan::Breach::kHalfWide, AdriftPlan::Breach::kHigh - kMiddle}, kMiddle - 0.015f, 30, 0.24f, plan.seed);
        tear.from = -0.05f;
        tear.to = plan.breach.gap + 1.5f;
        MeshData skin = ShellOf(hull);
        for (MeshVertex& vertex : skin.vertices)
        {
            vertex.position += at;
        }
        reach = LoadingAside([&] { return tear.Reach(skin, plan.breach.gap); });
        LoadingAside([&] { TearModel(hull, tear, at); return 0; });
    }
    {
        MapBuilder map(scene, meshes, &physics, "adrift_");
        map.BeginBatching();
        map.Track(&m_entities, &m_bodies, &m_meshes);
        map.SetStructure(group);
        map.SetTurn(at, turn);
        if (torn)
        {
            // A smaller hole in the wall of the room than in her skin
            constexpr float kThick = 0.16f;
            HullTear wall = tear;
            wall.edge = HullTear::Ragged({AdriftPlan::Breach::kHalfWide * 0.84f, AdriftPlan::Breach::kHigh - 1.15f}, 1.15f - 0.015f, 30, 0.2f, plan.seed);
            wall.to = kThick;
            HullTear past = tear;
            past.from = kThick;
            const Material scorched = Material::Diffuse(glm::vec3(1.0f), 0.75f);
            map.AddMesh("adrift_tear", Transform{}, tear.Throat(wall.edge, 0.0f, kThick, reach, plan.seed), scorched);
            map.AddMesh("adrift_loose", Transform{}, tear.Loose(wall.edge, 0.0f, kThick, reach, plan.seed), scorched, false);
            const uint32_t paint = glm::packUnorm4x8(glm::vec4(plan.look.primary, 1.0f));
            map.AddMesh("adrift_tear", Transform{}, tear.Shards(reach, 0.75f, paint, plan.seed + 3u), Material::Diffuse(glm::vec3(1.0f), 0.55f), false);
            map.SetTears({wall, past});
            map.SetSoot({{tear.at, 3.0f}});
        }
        Builder b(map);
        RaiseRooms(b, layout);
    }
    LoadingRest();

    ModelAsset fitted = ShipMap::FittingsModel(plan.look);
    if (torn)
    {
        TearModel(fitted, tear, at);
    }
    for (ModelPart& part : fitted.parts)
    {
        // Nothing lit on her with her power gone
        part.emissive = dead ? 0.0f : part.emissive;
        if (part.name.starts_with("solid_") && part.shape == PartShape::Mesh && !part.mesh.vertices.empty())
        {
            const AABB box = part.mesh.ComputeBounds();
            Transform where;
            where.position = home.Apply((box.min + box.max) * 0.5f);
            where.rotation = turn;
            const BodyHandle body = physics.CreateBox(glm::max((box.max - box.min) * 0.5f, glm::vec3(0.005f)), where, BodyMotion::Static);
            physics.SetOverlapGroup(body, group);
            physics.SetTag(body, Surfaces::StepOfSet("", true));
            m_bodies.push_back(body);
        }
    }
    laid(fitted);
    m_fittings.SetMerged(true);
    m_fittings.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(fitted)), home, 0, "adrift_fittings_");
    m_fittings.SetWeathering(scene, 0.0f);
    LoadingRest();

    // Her outside, her legs' pods shut
    for (int leg = 0; leg < ShipMap::LegCount(); ++leg)
    {
        const glm::vec3 hinge = ShipMap::GearHinge(leg);
        const float podHalf = kPodHalf * GearScale();
        for (int side = 0; side < 2; ++side)
        {
            for (ModelPart part : ShipMap::PodDoorModel(side).parts)
            {
                part.color = part.color == kGearPaint ? plan.look.primary : part.color == kGearStripe ? plan.look.accent : part.color;
                part.position += glm::vec3(hinge.x + (side == 0 ? -podHalf : podHalf), kBelly - kPodDepth, hinge.z + PodMiddle(leg));
                part.name += "_" + std::to_string(leg) + "_" + std::to_string(side);
                hull.parts.push_back(std::move(part));
            }
        }
    }
    if (const MeshData shell = ShellOf(hull); !shell.indices.empty())
    {
        Transform where;
        where.position = at;
        where.rotation = turn;
        const BodyHandle body = physics.CreateMeshBody(shell, where);
        physics.SetOverlapGroup(body, group);
        physics.SetTag(body, Surfaces::StepOfSet("", true));
        m_bodies.push_back(body);
    }
    if (!burnt.empty())
    {
        MeshData gashes;
        LoadingAside([&]
        {
            const glm::mat4 stands = glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn);
            for (ModelPart& part : hull.parts)
            {
                MeshData mesh = part.visible && part.glass <= 0.0f ? hull.BuildPartMesh(part) : MeshData{};
                if (mesh.vertices.empty())
                {
                    continue;
                }
                // In her own frame, buckled there
                const glm::mat4 own = hull.PartMatrixAt(part, nullptr, 0.0f);
                MeshData buckled;
                buckled.Append(mesh, own);
                Crumple(buckled, (plan.low + plan.high) * 0.5f, (plan.high - plan.low) * 0.5f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 0.14f, glm::vec4(plan.breach.at + glm::vec3(0.0f, 1.15f, 0.0f), 2.2f), plan.seed);
                mesh = MeshData{};
                mesh.Append(buckled, glm::inverse(own));
                Soot(mesh, stands * own, burnt);
                part.mesh = std::move(mesh);
                part.shape = PartShape::Mesh;
                part.size = glm::vec3(1.0f);
            }
            // Torn in other places too, through her skin alone
            const MeshData skin = ShellOf(hull);
            std::vector<glm::vec3> gashed{{0.0f, plan.breach.at.y, plan.breach.at.z}};
            for (uint32_t k = 0; k < 40u && gashed.size() < 7; ++k)
            {
                Rolls own{0x6A54ull * (static_cast<uint64_t>(plan.seed) + 1u) + k * 977ull};
                std::array<float, 5> rolled;
                std::generate(rolled.begin(), rolled.end(), [&] { return own.Unit(); });
                const auto unit = [&](size_t n) { return rolled[n]; };
                const float side = unit(0) < 0.62f ? plan.breach.side : -plan.breach.side;
                HullTear gash;
                gash.out = {side, 0.0f, 0.0f};
                gash.along = {0.0f, 0.0f, -side};
                gash.at = {0.0f, plan.breach.at.y + 0.7f + 1.6f * unit(1), glm::mix(plan.low.z + 3.0f, plan.high.z - 3.0f, unit(2))};
                gash.to = 60.0f;
                const glm::vec2 wide{0.8f + 1.2f * unit(3), 0.4f + 0.55f * unit(4)};
                gash.edge = HullTear::Ragged(wide, wide.y + 1.0f, 26, 0.4f, plan.seed + k * 31u);
                if (std::any_of(gashed.begin(), gashed.end(), [&](const glm::vec3& other) { return glm::distance(glm::vec2(other.x, other.z), glm::vec2(side * 0.01f, gash.at.z)) < 6.0f; }))
                {
                    continue;
                }
                const std::vector<float> skinAt = gash.Fit(skin);
                if (skinAt.empty())
                {
                    continue;
                }
                TearModel(hull, gash, glm::vec3(0.0f));
                gashes.Append(gash.Pit(skinAt, 0.28f, plan.seed + k), glm::translate(glm::mat4(1.0f), at));
                gashes.Append(gash.Shards(skinAt, 0.55f, glm::packUnorm4x8(glm::vec4(plan.look.primary * 0.6f, 1.0f)), plan.seed + k), glm::translate(glm::mat4(1.0f), at));
                gashed.push_back({0.0f, gash.at.y, gash.at.z});
            }
            return 0;
        });
        LoadingRest();
        MapBuilder map(scene, meshes, nullptr, "adrift_gash_");
        map.Track(&m_entities, &m_bodies, &m_meshes);
        map.SetTurn(at, turn);
        map.AddMesh("adrift_gash", Transform{}, gashes, Material::Diffuse(glm::vec3(1.0f), 0.65f), false);
    }
    for (ModelPart& part : hull.parts)
    {
        part.emissive = dead ? 0.0f : part.emissive;
    }
    laid(hull);
    m_hull.SetMerged(true);
    m_hull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(hull)), home, 0, "adrift_hull_");
    m_hull.SetFarVisible(scene);
    m_panes.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(PanesModel()), home, 0, "adrift_pane_");
    // Her bay's doors: hanging open for whoever comes aboard that way, shut on one come down
    {
        const ModelAsset doors = BayDoorsOf(!torn);
        const glm::vec3 middle{0.0f, 0.0f, (kDoorsFront + kDoorsBack) * 0.5f};
        for (const ModelPart& part : doors.parts)
        {
            if (!part.name.starts_with("door_"))
            {
                continue;
            }
            MeshData mesh;
            mesh.Append(doors.BuildPartMesh(part), doors.PartMatrixAt(part, nullptr, 0.0f));
            Transform where;
            where.position = home.Apply(middle);
            where.rotation = turn;
            const BodyHandle body = physics.CreateMeshBody(mesh, where);
            physics.SetOverlapGroup(body, group);
            physics.SetTag(body, Surfaces::StepOfSet("deck_plate", true));
            m_bodies.push_back(body);
        }
        m_ways.emplace_back();
        m_ways.back().SetMerged(true);
        m_ways.back().Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(doors), {home.Apply(middle), turn}, 0, torn ? "adrift_bay_shut_" : "adrift_bay_open_");
        m_ways.back().SetFarVisible(scene);
    }
    // Her suit locker, the controls by her way in, and every screen with nothing on it
    for (const ModelSocket& socket : rooms->sockets)
    {
        const bool locker = socket.name == "suit_locker";
        if (!locker && !socket.name.starts_with("hatch_control_"))
        {
            continue;
        }
        const CinePose stands{home.Apply(socket.position), turn * socket.Rotation()};
        ModelAsset model = *ShipModel(locker ? "suit_locker" : "door_control");
        for (ModelPart& part : model.parts)
        {
            part.emissive = dead ? 0.0f : part.emissive;
        }
        laid(model);
        for (const ModelPart& part : model.parts)
        {
            if (part.name.starts_with("solid_") && part.shape == PartShape::Mesh && !part.mesh.vertices.empty())
            {
                const AABB box = part.mesh.ComputeBounds();
                Transform where;
                where.position = stands.Apply((box.min + box.max) * 0.5f);
                where.rotation = stands.rotation;
                const BodyHandle body = physics.CreateBox(glm::max((box.max - box.min) * 0.5f, glm::vec3(0.005f)), where, BodyMotion::Static);
                physics.SetOverlapGroup(body, group);
                physics.SetTag(body, Surfaces::StepOfSet("", true));
                m_bodies.push_back(body);
            }
        }
        m_ways.emplace_back();
        m_ways.back().SetMerged(true);
        m_ways.back().Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(model)), stands, 0, "adrift_" + socket.name + "_");
        m_ways.back().SetWeathering(scene, 0.0f);
    }
    {
        MapBuilder map(scene, meshes, nullptr, "adrift_screen_");
        map.BeginBatching();
        map.Track(&m_entities, &m_bodies, &m_meshes);
        map.SetTurn(at, turn);
        if (torn)
        {
            map.SetTears({tear});
        }
        Material glass = Material::Diffuse(glm::vec3(0.006f, 0.007f, 0.008f), 0.12f);
        glass.weathering = 0.0f;
        for (const DeadScreen& screen : ScreensOf(*rooms))
        {
            Transform where;
            where.position = at + screen.at.position;
            where.rotation = screen.at.rotation;
            map.AddMesh("adrift_screen", where, ScreenBezelMesh(screen.size, screen.style), ScreenBezelMaterial());
            Transform pane = where;
            pane.position += where.rotation * glm::vec3(0.0f, 0.0f, -0.001f);
            map.AddMesh("adrift_glass", pane, Primitives::Box({screen.size.x, screen.size.y, 0.002f}), glass);
        }
        map.FlushBatches();
    }
    LoadingRest();

    // Her way in left down
    for (size_t i = 0; layout != nullptr && i < layout->ramps.size(); ++i)
    {
        const ShipLayout::Ramp& ramp = layout->ramps[i];
        const CinePose hinge{home.Apply(ramp.hinge), turn * RampTurn(ramp)};
        WayIn way = WayIn::Build(ramp, RampGround(ramp), plan.look.primary);
        if (WayIn::Piece flap; i == 0 && ShipMap::WayFlap(ramp, plan.look, flap))
        {
            way.pieces.push_back(std::move(flap));
        }
        for (size_t k = 0; k < way.pieces.size(); ++k)
        {
            const WayIn::Piece& piece = way.pieces[k];
            if (piece.lit)
            {
                continue;
            }
            const CinePose down = piece.At(1.0f, 0.0f);
            const CinePose stands{hinge.Apply(down.position), hinge.rotation * down.rotation};
            m_ways.emplace_back();
            m_ways.back().SetMerged(true);
            m_ways.back().Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(piece.model), stands, 0, "adrift_way" + std::to_string(i) + "_" + std::to_string(k) + "_");
            m_ways.back().SetFarVisible(scene);
            for (const WayIn::Solid& solid : piece.solids)
            {
                Transform where;
                where.position = stands.Apply(solid.centre);
                where.rotation = stands.rotation * solid.turn;
                const BodyHandle body = physics.CreateBox(solid.half, where, BodyMotion::Static);
                physics.SetOverlapGroup(body, group);
                physics.SetTag(body, Surfaces::StepOfSet("deck_plate", true));
                m_bodies.push_back(body);
            }
        }
    }

    // Her lamps, some of them gone
    int count = 0;
    Rolls rolls{0x1A3F5ull * (static_cast<uint64_t>(plan.seed) + 1u)};
    for (const ModelSocket& socket : rooms->sockets)
    {
        const bool flood = socket.name.starts_with("lamp_flood");
        const bool wall = socket.name.starts_with("lamp_wall");
        if (lights != nullptr && (flood || wall || socket.name.starts_with("lamp_ceiling")))
        {
            // Its room, the smallest round it
            const AdriftPlan::Room* in = nullptr;
            float smallest = 1.0e9f;
            for (const AdriftPlan::Room& room : plan.rooms)
            {
                const glm::vec3 size = room.high - room.low;
                if (glm::all(glm::greaterThanEqual(socket.position, room.low - 0.05f)) && glm::all(glm::lessThanEqual(socket.position, room.high + 0.05f)) && size.x * size.z < smallest)
                {
                    smallest = size.x * size.z;
                    in = &room;
                }
            }
            const glm::vec3 low = in != nullptr ? in->low - glm::vec3(0.0f, 0.05f, 0.0f) : socket.position - glm::vec3(3.0f);
            const glm::vec3 high = in != nullptr ? in->high : socket.position + glm::vec3(3.0f);
            const float draw = rolls.Unit();
            const LightMood mood = draw < 0.6f ? LightMood::Steady : draw < 0.74f ? LightMood::Flicker : draw < 0.86f ? LightMood::Failing : LightMood::Dead;
            const int lamp = lights->Add(scene, meshes, flood ? LightKind::Flood : wall ? LightKind::Wall : LightKind::Ceiling, mood, home.Apply(socket.position), {0.0f, -1.0f, 0.0f}, circuit,
                                         static_cast<uint32_t>(rolls.Unit() * 1.0e6f) | 1u, flood ? 14.0f : wall ? 6.0f : 7.5f);
            const bool along = !flood && !wall && high.x - low.x < 2.6f && high.z - low.z > high.x - low.x;
            if (along)
            {
                lights->Refit(scene, lamp, home.Apply(socket.position), {0.0f, -1.0f, 0.0f}, 7.5f, circuit, facing(glm::half_pi<float>()));
            }
            // Turned, no wider than it was by more than half of what that takes
            const glm::vec3 half = (high - low) * 0.5f;
            const glm::mat3 basis = glm::mat3_cast(turn);
            const glm::vec3 round = glm::abs(basis[0]) * half.x + glm::abs(basis[1]) * half.y + glm::abs(basis[2]) * half.z;
            const bool swapped = std::abs(basis[0].x) < 0.7f;
            const glm::vec3 own = swapped ? glm::vec3(half.z, half.y, half.x) : half;
            const glm::vec3 middle = home.Apply((low + high) * 0.5f);
            const glm::vec3 wide = glm::mix(own, round, glm::vec3(0.5f, 1.0f, 0.5f));
            lights->Bound(lamp, middle - wide, middle + wide);
            if (mood != LightMood::Dead && count++ % 2 == 0)
            {
                lights->OnBattery(lamp, 0.35f);
            }
        }
        const glm::vec3 front = socket.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f);
        const float yaw = std::atan2(-front.x, -front.z);
        if (socket.name == "locker")
        {
            m_placements.lockers.push_back({home.Apply(socket.position), facing(yaw), false, lean(yaw)});
        }
        else if (socket.name.starts_with("ammo_") && m_placements.ammoCrates.empty())
        {
            m_placements.ammoCrates.push_back({home.Apply(socket.position), facing(yaw), true, lean(yaw)});
        }
    }
    if (layout == nullptr)
    {
        m_placements.lockers.push_back({home.Apply({kHalf - 0.47f, kDeck, 0.75f}), facing(glm::radians(90.0f)), false, lean(glm::radians(90.0f))});
        m_placements.ammoCrates.push_back({home.Apply(kBenchAmmo), facing(glm::radians(180.0f)), true, lean(glm::radians(180.0f))});
    }
}

void ShipAdrift::Clear(Scene& scene, PhysicsWorld& physics)
{
    m_fittings.Clear(scene, nullptr);
    m_hull.Clear(scene, nullptr);
    m_panes.Clear(scene, nullptr);
    for (VehicleProp& way : m_ways)
    {
        way.Clear(scene, nullptr);
    }
    m_ways.clear();
    for (const Entity entity : m_entities)
    {
        scene.Destroy(entity);
    }
    for (const BodyHandle body : m_bodies)
    {
        physics.DestroyBody(body);
    }
    for (const MeshHandle mesh : m_meshes)
    {
        m_library->Release(mesh);
    }
    m_entities.clear();
    m_bodies.clear();
    m_meshes.clear();
    m_placements = {};
}
} // namespace pred
