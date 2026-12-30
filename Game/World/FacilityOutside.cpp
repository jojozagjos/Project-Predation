#include "Game/World/FacilityOutside.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace pred
{
namespace FacilityOutside
{
namespace
{
using Kind = FacilityMap::Piece::Kind;
using Form = FacilityMap::Dressing::Form;
using Windows = FacilityLayout::Outside::Windows;
constexpr float kCell = FacilityLayout::kCell;
constexpr float kStorey = FacilityLayout::kStorey;

// How far each kind of thing stands out from the cladding, all different
constexpr float kInto = 0.012f;
constexpr float kGlassOut = 0.01f;
constexpr float kStripeProud = 0.035f;
constexpr float kBandProud = 0.05f;
constexpr float kFrameProud = 0.07f;
constexpr float kJambProud = 0.09f;
constexpr float kRibProud = 0.1f;
constexpr float kCornerProud = 0.14f;
// The frame round a way out
constexpr float kJamb = 0.15f;

class Random
{
public:
    explicit Random(uint64_t seed) : m_state(seed) {}
    uint64_t Next()
    {
        uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float Unit() { return static_cast<float>(Next() >> 40) / static_cast<float>(1ull << 24); }
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    int Int(int low, int high) { return low + static_cast<int>(Next() % static_cast<uint64_t>(high - low + 1)); }

private:
    uint64_t m_state;
};

// One straight run of the building's outside wall (FacilityLayout::OuterWall)
struct Face
{
    int side = 0;
    bool alongX = false; // the sides facing -z and +z run along x
    float skin = 0.0f;
    float outward = 1.0f;
    float from = 0.0f;   // along it, from end to end
    float to = 0.0f;
    float cellsFrom = 0.0f; // where cell 0 begins, along it
    int line = 0;
    int first = 0;
    int last = 0;
    int low = 0;
    int high = 0;
};

struct Builder
{
    const FacilityLayout& layout;
    FacilityMap::Blueprint& out;

    float Base(int floor) const { return layout.origin.y + static_cast<float>(floor) * kStorey; }
    float X(float cells) const { return layout.origin.x + cells * kCell; }
    float Z(float cells) const { return layout.origin.z + cells * kCell; }

    void Add(Form form, Kind kind, glm::vec3 centre, glm::vec3 size, glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        FacilityMap::Dressing dressing;
        dressing.form = form;
        dressing.kind = kind;
        dressing.centre = centre;
        dressing.size = size;
        dressing.rotation = rotation;
        out.dressing.push_back(dressing);
    }

    void Felt(glm::vec3 centre, glm::vec3 size, float yaw = 0.0f)
    {
        FacilityMap::Piece solid;
        solid.kind = Kind::Furniture;
        solid.centre = centre;
        solid.size = size;
        solid.yaw = yaw;
        out.pieces.push_back(solid);
    }

    Face FaceOf(int side, int line, int first, int last, int low, int high) const
    {
        const float past = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
        Face face;
        face.side = side;
        face.alongX = side >= 2;
        face.outward = side == 0 || side == 2 ? -1.0f : 1.0f;
        face.skin = (face.alongX ? Z(static_cast<float>(line)) : X(static_cast<float>(line))) + face.outward * past;
        face.cellsFrom = face.alongX ? X(0.0f) : Z(0.0f);
        face.from = face.cellsFrom + static_cast<float>(first) * kCell;
        face.to = face.cellsFrom + static_cast<float>(last) * kCell;
        face.line = line;
        face.first = first;
        face.last = last;
        face.low = low;
        face.high = high;
        return face;
    }

    // A box on a face
    void OnFace(const Face& face, Kind kind, float a, float b, float low, float high, float back, float front)
    {
        if (b - a < 0.005f || high - low < 0.005f)
        {
            return;
        }
        // Along z a few millimetres shorter top and bottom
        if (!face.alongX)
        {
            low += 0.005f;
            high -= 0.005f;
        }
        const float n0 = face.skin + face.outward * back;
        const float n1 = face.skin + face.outward * front;
        const float lo = std::min(n0, n1);
        const float hi = std::max(n0, n1);
        const glm::vec3 min = face.alongX ? glm::vec3(a, low, lo) : glm::vec3(lo, low, a);
        const glm::vec3 max = face.alongX ? glm::vec3(b, high, hi) : glm::vec3(hi, high, b);
        Add(Form::Box, kind, (min + max) * 0.5f, max - min);
    }

    void Lining(const Face& face, float a, float b, float low, float high, Kind kind, bool foot)
    {
        constexpr float kThick = 0.012f;
        constexpr float kBack = FacilitySpec::kCladding + 0.03f;
        OnFace(face, kind, a, b, high - kThick, high, -kBack, -0.002f);
        OnFace(face, kind, a, a + kThick, low, high - kThick, -kBack, -0.002f);
        OnFace(face, kind, b - kThick, b, low, high - kThick, -kBack, -0.002f);
        if (foot)
        {
            OnFace(face, kind, a + kThick, b - kThick, low, low + kThick, -kBack, -0.002f);
        }
    }

    // The ways out through a face, by where their middles are along it
    std::vector<std::pair<float, const FacilityLayout::Exit*>> ExitSpans(const Face& face) const
    {
        std::vector<std::pair<float, const FacilityLayout::Exit*>> spans;
        if (face.low > layout.ground || face.high <= layout.ground)
        {
            return spans;
        }
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            const int line = exit.side == 0 ? exit.cell.x : exit.side == 1 ? exit.cell.x + 1 : exit.side == 2 ? exit.cell.y : exit.cell.y + 1;
            const int along = face.alongX ? exit.cell.x : exit.cell.y;
            if (exit.side == face.side && line == face.line && along >= face.first && along < face.last)
            {
                spans.push_back({face.cellsFrom + (static_cast<float>(along) + 0.5f) * kCell, &exit});
            }
        }
        return spans;
    }
    std::vector<float> ExitsOn(const Face& face) const
    {
        std::vector<float> middles;
        for (const auto& [mid, exit] : ExitSpans(face))
        {
            middles.push_back(mid);
        }
        return middles;
    }

    // As OnFace, but leaving out every way out's frame
    void OnFaceRound(const Face& face, Kind kind, float a, float b, float low, float high, float back, float front)
    {
        std::vector<std::pair<float, float>> holes;
        for (const auto& [mid, exit] : ExitSpans(face))
        {
            // Into the frame's sides
            const float half = FacilitySpec::ExitWidth(*exit) * 0.5f + kJamb * 0.5f;
            holes.push_back({mid - half, mid + half});
        }
        std::sort(holes.begin(), holes.end());
        float at = a;
        for (const auto& [h0, h1] : holes)
        {
            if (h1 <= at || h0 >= b)
            {
                continue;
            }
            OnFace(face, kind, at, std::min(h0, b), low, high, back, front);
            at = std::max(at, h1);
        }
        OnFace(face, kind, at, b, low, high, back, front);
    }

    // Whether a bay of a floor has a window
    bool Windowed(const Face& face, int floor, int i, const std::vector<float>& exits) const
    {
        const float mid = face.cellsFrom + (static_cast<float>(i) + 0.5f) * kCell;
        const bool door = floor == layout.ground && std::any_of(exits.begin(), exits.end(), [&](float at) { return std::abs(at - mid) < 0.1f; });
        const int every = std::max(layout.outside.windowEvery, 1);
        return !door && i % every == 0;
    }

    // Where a face's ribs stand
    std::vector<int> Ribs(const Face& face) const
    {
        std::vector<int> ribs;
        const FacilityLayout::Outside& look = layout.outside;
        if (look.ribEvery <= 0 || look.windows == Windows::Strip)
        {
            return ribs;
        }
        const std::vector<float> exits = ExitsOn(face);
        for (int k = face.first + 1; k < face.last; ++k)
        {
            const float at = face.cellsFrom + static_cast<float>(k) * kCell;
            if (k % look.ribEvery == 0 && !(HallBehind(face, k - 1) && HallBehind(face, k)) && std::none_of(exits.begin(), exits.end(), [&](float mid) { return std::abs(at - mid) < kCanopyWidth * 0.5f + 0.3f; }))
            {
                ribs.push_back(k);
            }
        }
        return ribs;
    }

    // Where a face's punched or tall windows go along it
    std::vector<float> WindowSpots(const Face& face) const
    {
        std::vector<float> spots;
        std::vector<int> edges{face.first};
        for (const int k : Ribs(face))
        {
            edges.push_back(k);
        }
        edges.push_back(face.last);
        const int every = std::max(layout.outside.windowEvery, 1);
        for (size_t p = 0; p + 1 < edges.size(); ++p)
        {
            const int bays = edges[p + 1] - edges[p];
            const float from = face.cellsFrom + static_cast<float>(edges[p]) * kCell;
            // A panel two bays wide has a window to each, either side of its middle
            if (bays == 2)
            {
                spots.push_back(from + kCell * 0.5f);
                spots.push_back(from + kCell * 1.5f);
                continue;
            }
            for (int j = 0; j < bays; ++j)
            {
                // How many bays out from the middle
                const int away = bays % 2 == 1 ? std::abs(j - bays / 2) : (j < bays / 2 ? bays / 2 - 1 - j : j - bays / 2);
                if (away % every == 0)
                {
                    spots.push_back(from + (static_cast<float>(j) + 0.5f) * kCell);
                }
            }
        }
        return spots;
    }

    void Window(const Face& face, float a, float b, float low, float high, const std::vector<float>& bars = {})
    {
        constexpr float kFrame = FacilityOutside::kWindowFrame;
        const float n = face.skin + face.outward * kGlassOut;
        const glm::vec3 facing = face.alongX ? glm::vec3(0.0f, 0.0f, face.outward) : glm::vec3(face.outward, 0.0f, 0.0f);
        const glm::vec3 middle = face.alongX ? glm::vec3((a + b) * 0.5f, (low + high) * 0.5f, n) : glm::vec3(n, (low + high) * 0.5f, (a + b) * 0.5f);
        Add(Form::Pane, Kind::Glazing, middle, {b - a - kFrame, high - low - kFrame, 0.0f},
            glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f)));
        OnFace(face, Kind::Trim, a, b, high - kFrame, high, -kInto, kFrameProud);
        OnFace(face, Kind::Trim, a, a + kFrame, low, high - kFrame, -kInto, kFrameProud);
        OnFace(face, Kind::Trim, b - kFrame, b, low, high - kFrame, -kInto, kFrameProud);
        // The sill: wider and further out than the frame
        OnFace(face, Kind::Trim, a - 0.06f, b + 0.06f, low - 0.06f, low + 0.05f, -kInto, kFrameProud + 0.06f);
        // The frame carried on into the opening round the glass
        Lining(face, a + kFrame + 0.01f, b - kFrame - 0.01f, low + 0.06f, high - kFrame - 0.01f, Kind::Trim, true);
        for (const float bar : bars)
        {
            const float y = low + (high - low) * bar;
            OnFace(face, Kind::Trim, a + kFrame, b - kFrame, y - 0.03f, y + 0.03f, -kInto, kFrameProud - 0.01f);
        }
    }

    std::vector<FacilityOutside::Window> Plan() const
    {
        std::vector<FacilityOutside::Window> windows;
        const Windows style = layout.outside.windows;
        if (style == Windows::None)
        {
            return windows;
        }
        const float size = layout.outside.windowSize;
        for (const FacilityLayout::OuterWall& wall : layout.OuterWalls())
        {
            const Face face = FaceOf(wall.side, wall.line, wall.from, wall.to, wall.low, wall.high);
            const std::vector<float> exits = ExitsOn(face);
            for (int f = std::max(face.low, layout.ground); f < face.high; ++f)
            {
                const float base = Base(f);
                const auto add = [&](int bay, float a, float b, float low, float high, bool tall)
                {
                    // None where the ground is banked up against it
                    const glm::vec2 on = face.alongX ? glm::vec2((a + b) * 0.5f, face.skin) : glm::vec2(face.skin, (a + b) * 0.5f);
                    const int past = face.side == 0 || face.side == 2 ? face.line - 1 : face.line;
                    const bool broke = face.alongX ? layout.ruin.Height(bay, past) > 0 : layout.ruin.Height(past, bay) > 0;
                    const float drifted = face.side >= 0 && face.side < 4 ? layout.outside.drifted[static_cast<size_t>(face.side)] : 0.0f;
                    if (ShaftBehind(face, f, bay) || broke || layout.GroundLevel() + layout.BankAt(on) > low - 0.15f ||
                        (drifted > 0.0f && layout.GroundLevel() + drifted > low + 0.3f))
                    {
                        return;
                    }
                    if (f == layout.ground && layout.outside.airlocks)
                    {
                        for (const auto& [mid, exit] : ExitSpans(face))
                        {
                            if (exit->tubed || (exit->roomy && !exit->bay))
                            {
                                continue;
                            }
                            const float inside = exit->bay ? FacilitySpec::kBayWidth + 0.6f : FacilitySpec::kAirlockWidth;
                            const float half = inside * 0.5f + FacilitySpec::kAirlockWall + 0.2f;
                            if (b > mid - half && a < mid + half)
                            {
                                return;
                            }
                        }
                    }
                    FacilityOutside::Window window;
                    window.side = face.side;
                    window.line = face.line;
                    window.bay = bay;
                    window.floor = f;
                    window.a = a;
                    window.b = b;
                    window.low = low;
                    window.high = high;
                    window.tall = tall;
                    // Only an opening through the wall, where there is a room
                    const FacilityLayout::Cell behind = CellAt(face, f, bay);
                    window.open = HallBehind(face, bay) || behind == FacilityLayout::Cell::Room || behind == FacilityLayout::Cell::Corridor || behind == FacilityLayout::Cell::Stair;
                    if (!window.open)
                    {
                        return;
                    }
                    windows.push_back(window);
                };
                // Glass from floor to floor where a concourse comes to the wall
                for (int i = face.first; i < face.last; ++i)
                {
                    const float from = face.cellsFrom + static_cast<float>(i) * kCell;
                    if (HallBehind(face, i) && !(f == layout.ground && std::any_of(exits.begin(), exits.end(), [&](float at) { return std::abs(at - from - kCell * 0.5f) < 0.1f; })))
                    {
                        add(i, from + 0.1f, from + kCell - 0.1f, base + 0.16f, base + kStorey - 0.5f, true);
                    }
                }
                if (style == Windows::Strip)
                {
                    // A band of glass along the floor, a pane to a bay, a bar between each
                    for (int i = face.first; i < face.last; ++i)
                    {
                        if (Windowed(face, f, i, exits) && !HallBehind(face, i))
                        {
                            const float from = face.cellsFrom + static_cast<float>(i) * kCell;
                            add(i, from + 0.22f, from + kCell - 0.22f, base + 1.0f, base + 2.35f, false);
                        }
                    }
                    continue;
                }
                for (const float mid : WindowSpots(face))
                {
                    if (f == layout.ground && std::any_of(exits.begin(), exits.end(), [&](float door) { return std::abs(door - mid) < 1.7f; }))
                    {
                        continue;
                    }
                    const int bay = static_cast<int>(std::floor((mid - face.cellsFrom) / kCell));
                    if (HallBehind(face, bay))
                    {
                        continue;
                    }
                    if (style == Windows::Punched)
                    {
                        // Its sill where it always is, a smaller one shorter from the top down
                        add(bay, mid - 0.65f * size, mid + 0.65f * size, base + 1.05f, base + 1.05f + 1.25f * size, false);
                    }
                    else
                    {
                        add(bay, mid - 0.5f * size, mid + 0.5f * size, base + 0.5f, base + 0.5f + 2.25f * size, true);
                    }
                }
            }
        }
        return windows;
    }

    // The cell behind a face at `bay` along it, on a floor
    FacilityLayout::Cell CellAt(const Face& face, int floor, int bay) const
    {
        const int across = face.side == 0 || face.side == 2 ? face.line : face.line - 1;
        return face.alongX ? layout.At(floor, bay, across) : layout.At(floor, across, bay);
    }

    // Whether a concourse comes to a face at a bay of it
    bool HallBehind(const Face& face, int bay) const
    {
        const int across = face.side == 0 || face.side == 2 ? face.line : face.line - 1;
        return face.alongX ? layout.Concourse(bay, across) : layout.Concourse(across, bay);
    }

    // Whether the cell behind a bay of a face is a stairwell's
    bool ShaftBehind(const Face& face, int floor, int bay) const
    {
        const int across = face.side == 0 || face.side == 2 ? face.line : face.line - 1;
        const glm::ivec2 cell = face.alongX ? glm::ivec2(bay, across) : glm::ivec2(across, bay);
        return layout.WellAt(floor, cell.x, cell.y) >= 0;
    }

    // Each window drawn on its wall
    void Glaze()
    {
        for (const FacilityOutside::Window& window : Plan())
        {
            const Face face = FaceOf(window.side, window.line, window.bay, window.bay + 1, window.floor, window.floor + 1);
            Window(face, window.a, window.b, window.low, window.high, window.tall ? std::vector<float>{FacilityOutside::kWindowBar} : std::vector<float>{});
        }
    }

    // What has become of the building, on its walls: smoke out of its windows, or years of rain
    void Wear(Random& random)
    {
        const bool burnt = layout.condition == FacilityLayout::Condition::Burnt;
        if ((!burnt && layout.condition != FacilityLayout::Condition::Abandoned) || layout.outside.subsea || layout.outside.sealed)
        {
            return;
        }
        const auto stain = [&](const Face& face, float a, float b, float low, float high, const glm::vec3& tint, float fade, float from)
        {
            a = std::max(a, face.from + 0.05f);
            b = std::min(b, face.to - 0.05f);
            if (b - a < 0.2f || high - low < 0.15f)
            {
                return;
            }
            const float proud = face.skin + face.outward * 0.012f;
            const glm::vec3 n = face.alongX ? glm::vec3(0.0f, 0.0f, face.outward) : glm::vec3(face.outward, 0.0f, 0.0f);
            Add(Form::Patch, Kind::Cladding, face.alongX ? glm::vec3((a + b) * 0.5f, (low + high) * 0.5f, proud) : glm::vec3(proud, (low + high) * 0.5f, (a + b) * 0.5f),
                {b - a, high - low, fade}, glm::angleAxis(std::atan2(-n.x, -n.z), glm::vec3(0.0f, 1.0f, 0.0f)));
            FacilityMap::Dressing& patch = out.dressing.back();
            patch.tint = tint;
            patch.shape = static_cast<uint32_t>(random.Next());
            patch.from = from;
        };
        for (const FacilityOutside::Window& window : Plan())
        {
            const Face face = FaceOf(window.side, window.line, window.bay, window.bay + 1, window.floor, window.floor + 1);
            const float over = Base(window.floor) + kStorey - 0.34f;
            if (burnt && random.Unit() < 0.5f)
            {
                const float high = std::min(window.high + random.Range(0.5f, 1.7f), over);
                stain(face, window.a - random.Range(0.1f, 0.9f), window.b + random.Range(0.1f, 0.9f), window.high + 0.02f, high, glm::vec3(random.Range(0.05f, 0.2f)), 0.6f, -1.0f);
                stain(face, window.a - random.Range(-0.2f, 0.5f), window.b + random.Range(-0.2f, 0.5f), window.high + 0.02f, window.high + (high - window.high) * random.Range(0.4f, 0.9f),
                      glm::vec3(0.2f), 0.6f, -1.0f);
            }
            else if (!burnt && random.Unit() < 0.7f)
            {
                stain(face, window.a - 0.08f, window.b + 0.08f, std::max(window.low - random.Range(0.45f, 0.95f), Base(window.floor) + 0.06f), window.low - 0.05f, {0.55f, 0.52f, 0.45f}, 0.8f, 1.0f);
            }
        }
    }

    // What runs along a face
    void Lines(const Face& face)
    {
        const FacilityLayout::Outside& look = layout.outside;
        const float ground = Base(layout.ground);
        const float foot = face.low <= layout.ground ? ground : Base(face.low);
        // Rising from the ground
        const bool fromGround = face.low < layout.ground || face.low == 0;
        const float top = Base(face.high) + FacilitySpec::kParapet;
        // Where the building broke away (FacilityLayout::Ruin)
        const auto along = [&](float a, float b, int storeys, const auto& draw)
        {
            float start = a;
            for (int bay = face.first; bay <= face.last; ++bay)
            {
                const float b0 = face.cellsFrom + static_cast<float>(bay) * kCell;
                const bool inside = bay < face.last && FellPast(face, bay) >= storeys;
                if (bay == face.last || inside)
                {
                    const float end = bay == face.last ? b : b0;
                    if (end - start > 0.01f)
                    {
                        draw(start, end);
                    }
                    start = b0 + kCell;
                }
            }
        };
        if (look.bands)
        {
            if (fromGround)
            {
                along(face.from, face.to, layout.ground + 1, [&](float a, float b) { OnFaceRound(face, Kind::Trim, a, b, ground - 0.3f, ground + 0.4f, -kInto, kBandProud); });
            }
            for (int f = std::max(face.low, layout.ground) + 1; f < face.high; ++f)
            {
                along(face.from, face.to, f, [&](float a, float b) { OnFace(face, Kind::Trim, a, b, Base(f) - 0.32f, Base(f) + 0.04f, -kInto, kBandProud); });
            }
        }
        if (look.stripe)
        {
            along(face.from, face.to, face.high, [&](float a, float b) { OnFace(face, Kind::Accent, a, b, top - 0.6f, top - 0.28f, -kInto, kStripeProud); });
        }
        for (const int k : Ribs(face))
        {
            const float at = face.cellsFrom + static_cast<float>(k) * kCell;
            const int fell = std::max(k > face.first ? FellPast(face, k - 1) : 0, k < face.last ? FellPast(face, k) : 0);
            if (fell >= face.high)
            {
                continue;
            }
            // Into the ground at its foot
            const float from = fell > layout.ground ? Base(fell) : fromGround ? foot - 0.25f : foot;
            OnFace(face, Kind::Trim, at - 0.15f, at + 0.15f, from, top, -kInto, kRibProud);
        }
    }

    int FellPast(const Face& face, int bay) const
    {
        const int past = face.side == 0 || face.side == 2 ? face.line - 1 : face.line;
        return face.alongX ? layout.ruin.Height(bay, past) : layout.ruin.Height(past, bay);
    }

    // A point on a face
    glm::vec3 OnFacePoint(const Face& face, float a, float y, float away) const
    {
        const float n = face.skin + face.outward * away;
        return face.alongX ? glm::vec3(a, y, n) : glm::vec3(n, y, a);
    }

    // Built for the sea's floor (Outside::subsea)
    void Subsea(Random& random)
    {
        for (const FacilityLayout::OuterWall& wall : layout.OuterWalls())
        {
            const Face face = FaceOf(wall.side, wall.line, wall.from, wall.to, wall.low, wall.high);
            const float foot = Base(face.low);
            const float top = Base(face.high);
            const std::vector<float> exits = ExitsOn(face);
            const float kClear = FacilitySpec::kAirlockWidth * 0.5f + FacilitySpec::kAirlockWall + 0.4f;
            const auto clear = [&](float a0, float a1)
            { return std::none_of(exits.begin(), exits.end(), [&](float door) { return a1 > door - kClear && a0 < door + kClear; }); };
            // Anodes along its foot, every couple of metres
            for (float a = face.from + 1.2f; a < face.to - 0.6f; a += 2.4f)
            {
                if (clear(a - 0.22f, a + 0.22f))
                {
                    OnFace(face, Kind::DarkSteel, a - 0.22f, a + 0.22f, foot + 0.18f, foot + 0.34f, -kInto, 0.13f);
                }
            }
            // The cable tray under the roof
            const bool overLocks = face.high - 1 > layout.ground || exits.empty();
            if (overLocks || clear(face.from, face.to))
            {
                OnFace(face, Kind::DarkSteel, face.from + 0.4f, face.to - 0.4f, top - 0.95f, top - 0.82f, 0.16f, 0.42f);
                for (float a = face.from + 0.8f; a < face.to - 0.6f; a += 1.8f)
                {
                    OnFace(face, Kind::DarkSteel, a - 0.03f, a + 0.03f, top - 0.97f, top - 0.8f, -kInto, 0.42f);
                }
            }
        }
        // On the highest roof
        int highest = 0;
        for (int z = 0; z < layout.depth; ++z)
        {
            for (int x = 0; x < layout.width; ++x)
            {
                highest = std::max(highest, layout.Height(x, z));
            }
        }
        std::vector<glm::ivec2> free;
        for (int z = 1; z + 1 < layout.depth; ++z)
        {
            for (int x = 1; x + 1 < layout.width; ++x)
            {
                if (layout.Height(x, z) == highest && layout.Height(x - 1, z) == highest && layout.Height(x + 1, z) == highest &&
                    layout.Height(x, z - 1) == highest && layout.Height(x, z + 1) == highest && layout.At(highest - 1, x, z) != FacilityLayout::Cell::Stair)
                {
                    free.push_back({x, z});
                }
            }
        }
        if (free.size() < 2)
        {
            return;
        }
        const float roof = Base(highest);
        const glm::ivec2 hatchAt = free[static_cast<size_t>(random.Int(0, static_cast<int>(free.size()) - 1))];
        glm::ivec2 sonarAt = free[static_cast<size_t>(random.Int(0, static_cast<int>(free.size()) - 1))];
        if (sonarAt == hatchAt)
        {
            sonarAt = free[(static_cast<size_t>(std::find(free.begin(), free.end(), hatchAt) - free.begin()) + free.size() / 2) % free.size()];
        }
        const glm::vec3 hatch{X(static_cast<float>(hatchAt.x) + 0.5f), roof, Z(static_cast<float>(hatchAt.y) + 0.5f)};
        Add(Form::Cylinder, Kind::Trim, hatch + glm::vec3(0.0f, 0.14f, 0.0f), glm::vec3(1.3f, 0.28f, 1.3f));
        Add(Form::Cylinder, Kind::Accent, hatch + glm::vec3(0.0f, 0.32f, 0.0f), glm::vec3(1.1f, 0.08f, 1.1f));
        Add(Form::Cylinder, Kind::DarkSteel, hatch + glm::vec3(0.0f, 0.42f, 0.0f), glm::vec3(0.45f, 0.06f, 0.45f));
        Add(Form::Cylinder, Kind::DarkSteel, hatch + glm::vec3(0.0f, 0.38f, 0.0f), glm::vec3(0.06f, 0.08f, 0.06f));
        Felt(hatch + glm::vec3(0.0f, 0.18f, 0.0f), glm::vec3(1.2f, 0.36f, 1.2f));
        const glm::vec3 sonar{X(static_cast<float>(sonarAt.x) + 0.5f), roof, Z(static_cast<float>(sonarAt.y) + 0.5f)};
        Add(Form::Box, Kind::Kit, sonar + glm::vec3(0.0f, 0.06f, 0.0f), glm::vec3(0.9f, 0.12f, 0.9f));
        Add(Form::Cylinder, Kind::Steel, sonar + glm::vec3(0.0f, 0.62f, 0.0f), glm::vec3(0.22f, 1.0f, 0.22f));
        Add(Form::Ball, Kind::Kit, sonar + glm::vec3(0.0f, 1.3f, 0.0f), glm::vec3(0.7f));
        Felt(sonar + glm::vec3(0.0f, 0.06f, 0.0f), glm::vec3(0.9f, 0.12f, 0.9f));
        Felt(sonar + glm::vec3(0.0f, 0.83f, 0.0f), glm::vec3(0.6f, 1.3f, 0.6f));
    }

    // A pier wrapping each outside corner, in the trim's colour
    void Corners()
    {
        const FacilityLayout::Outside& look = layout.outside;
        if (!look.bands && !look.stripe && look.ribEvery == 0 && look.windows == Windows::None)
        {
            return;
        }
        const float past = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
        for (const FacilityLayout::OuterCorner& corner : layout.OuterCorners())
        {
            if (corner.high <= layout.ground)
            {
                continue;
            }
            const glm::vec2 at{X(static_cast<float>(corner.at.x)), Z(static_cast<float>(corner.at.y))};
            const glm::vec2 o = glm::vec2(corner.out);
            const float top = Base(corner.high) + FacilitySpec::kParapet + FacilitySpec::kCapHeight + 0.04f;
            // The part standing highest here, and round the corner from it
            const glm::ivec2 mine = corner.at + glm::ivec2(corner.out.x < 0 ? 0 : -1, corner.out.y < 0 ? 0 : -1);
            const int besideX = layout.Height(mine.x + corner.out.x, mine.y);
            const int besideZ = layout.Height(mine.x, mine.y + corner.out.y);
            const int across = layout.Height(mine.x + corner.out.x, mine.y + corner.out.y);
            if (std::max(layout.ruin.Height(mine.x + corner.out.x, mine.y), layout.ruin.Height(mine.x, mine.y + corner.out.y)) > layout.ground)
            {
                continue;
            }
            for (int k = 0; k < 2; ++k)
            {
                const int low = std::max(across, k == 0 ? besideZ : besideX);
                const float foot = low < layout.ground || low == 0 ? Base(layout.ground) - 0.25f : Base(low);
                const glm::vec2 a = k == 0 ? glm::vec2(at.x - o.x * 0.3f, at.y + o.y * (past - kInto)) : glm::vec2(at.x + o.x * (past - kInto), at.y - o.y * 0.3f);
                const glm::vec2 b = at + o * (past + kCornerProud);
                const glm::vec3 min{std::min(a.x, b.x), foot, std::min(a.y, b.y)};
                const glm::vec3 max{std::max(a.x, b.x), top - (k == 0 ? 0.0f : 0.01f), std::max(a.y, b.y)};
                Add(Form::Box, Kind::Trim, (min + max) * 0.5f, max - min);
            }
        }
    }

    // A frame round every way out, and a canopy over it
    void Entrances()
    {
        const float ground = Base(layout.ground);
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            const int line = exit.side == 0 ? exit.cell.x : exit.side == 1 ? exit.cell.x + 1 : exit.side == 2 ? exit.cell.y : exit.cell.y + 1;
            const int along = exit.side >= 2 ? exit.cell.x : exit.cell.y;
            const Face face = FaceOf(exit.side, line, along, along + 1, 0, layout.ground + 1);
            const float mid = face.cellsFrom + (static_cast<float>(along) + 0.5f) * kCell;
            const float half = FacilitySpec::ExitWidth(exit) * 0.5f;
            const float head = ground + FacilitySpec::ExitHeight(exit);
            OnFace(face, Kind::Accent, mid - half - kJamb, mid - half, ground - 0.05f, head + kJamb, -kInto, kJambProud);
            OnFace(face, Kind::Accent, mid + half, mid + half + kJamb, ground - 0.05f, head + kJamb, -kInto, kJambProud);
            OnFace(face, Kind::Accent, mid - half, mid + half, head, head + kJamb, -kInto, kJambProud);
            Lining(face, mid - half, mid + half, ground + 0.012f, head, Kind::Accent, false);
            if (!layout.outside.canopies || exit.bay || exit.tubed || exit.covered || (exit.side == layout.exits.front().side && layout.Concourse(exit.cell.x, exit.cell.y)))
            {
                continue;
            }
            const float under = ground + kCanopyUnder;
            OnFace(face, Kind::Trim, mid - kCanopyWidth * 0.5f, mid + kCanopyWidth * 0.5f, under, under + kCanopyThick, -kInto, kCanopyOut);
            // Its fascia, in the accent colour, along its front edge
            OnFace(face, Kind::Accent, mid - kCanopyWidth * 0.5f - 0.01f, mid + kCanopyWidth * 0.5f + 0.01f, under - 0.04f, under + kCanopyThick + 0.03f,
                   kCanopyOut - 0.04f, kCanopyOut + 0.01f);
            // Two rods up from its front corners to the wall over it
            for (const float s : {-1.0f, 1.0f})
            {
                const float at = mid + s * (kCanopyWidth * 0.5f - 0.15f);
                const float n0 = face.skin + face.outward * (kCanopyOut - 0.12f);
                const float n1 = face.skin;
                const glm::vec3 lowEnd = face.alongX ? glm::vec3(at, under + kCanopyThick, n0) : glm::vec3(n0, under + kCanopyThick, at);
                const glm::vec3 highEnd = face.alongX ? glm::vec3(at, under + 1.1f, n1) : glm::vec3(n1, under + 1.1f, at);
                const glm::vec3 run = highEnd - lowEnd;
                Add(Form::Cylinder, Kind::Trim, (lowEnd + highEnd) * 0.5f, {0.05f, glm::length(run), 0.05f},
                    glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run)));
            }
        }
        // Round each doorway a floor down into a passage to another building
        for (const FacilityLayout::Exit& tunnel : layout.tunnels)
        {
            const int line = tunnel.side == 0 ? tunnel.cell.x : tunnel.side == 1 ? tunnel.cell.x + 1 : tunnel.side == 2 ? tunnel.cell.y : tunnel.cell.y + 1;
            const int along = tunnel.side >= 2 ? tunnel.cell.x : tunnel.cell.y;
            const Face face = FaceOf(tunnel.side, line, along, along + 1, 0, layout.ground);
            const float mid = face.cellsFrom + (static_cast<float>(along) + 0.5f) * kCell;
            const float half = FacilitySpec::kDoorWidth * 0.5f;
            const float floor = Base(layout.ground - 1);
            const float head = floor + FacilitySpec::kDoorHeight;
            OnFace(face, Kind::Trim, mid - half - kJamb, mid - half, floor, head + kJamb, -kInto, kJambProud);
            OnFace(face, Kind::Trim, mid + half, mid + half + kJamb, floor, head + kJamb, -kInto, kJambProud);
            OnFace(face, Kind::Trim, mid - half, mid + half, head, head + kJamb, -kInto, kJambProud);
        }
    }

    // One of the models that go on a wall (roof.py), its back on the wall at `a` along the face
    void Hang(const Face& face, const char* name, float a, float y, const glm::vec3& size = glm::vec3(1.0f))
    {
        const glm::vec3 facing = face.alongX ? glm::vec3(0.0f, 0.0f, face.outward) : glm::vec3(face.outward, 0.0f, 0.0f);
        FacilityMap::Dressing dressing;
        dressing.form = Form::Model;
        dressing.text = name;
        dressing.centre = OnFacePoint(face, a, y, 0.0f);
        dressing.size = size;
        dressing.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
        dressing.seen = 130.0f;
        out.dressing.push_back(dressing);
    }

    // The rain's pipes down its walls, hoods over its windows, and its vents and coolers between them
    void Fixtures(Random& random)
    {
        const FacilityLayout::Outside& look = layout.outside;
        if (look.subsea)
        {
            return;
        }
        const std::vector<FacilityOutside::Window> windows = Plan();
        const bool hooded = look.windows == Windows::Punched && random.Unit() < 0.6f;
        const float ground = Base(layout.ground);
        for (const FacilityLayout::OuterWall& wall : layout.OuterWalls())
        {
            const Face face = FaceOf(wall.side, wall.line, wall.from, wall.to, wall.low, wall.high);
            const bool drifted = look.drifted[static_cast<size_t>(std::clamp(face.side, 0, 3))] > 0.0f;
            // An outpost's front has its sign, its porch and its lights
            const bool front = look.outpost && !layout.exits.empty() && face.side == layout.exits.front().side;
            if (face.high <= layout.ground || face.low > layout.ground || front || drifted)
            {
                continue;
            }
            const std::vector<float> exits = ExitsOn(face);
            const std::vector<int> ribs = Ribs(face);
            std::vector<glm::vec2> hung;
            const auto clear = [&](float a, float half, float low, float high)
            {
                if (a - half < face.from + 0.35f || a + half > face.to - 0.35f)
                {
                    return false;
                }
                const int bay = static_cast<int>(std::floor((a - face.cellsFrom) / kCell));
                const auto over = [&](float from, float to) { return a + half > from && a - half < to; };
                return FellPast(face, bay) == 0 && !HallBehind(face, bay) &&
                       std::none_of(exits.begin(), exits.end(), [&](float at) { return over(at - 3.2f, at + 3.2f); }) &&
                       std::none_of(ribs.begin(), ribs.end(), [&](int k) { const float at = face.cellsFrom + static_cast<float>(k) * kCell; return over(at - 0.2f, at + 0.2f); }) &&
                       std::none_of(hung.begin(), hung.end(), [&](const glm::vec2& other) { return over(other.x, other.y); }) &&
                       std::none_of(windows.begin(), windows.end(), [&](const FacilityOutside::Window& w)
                                    { return w.side == face.side && w.line == face.line && over(w.a - 0.25f, w.b + 0.25f) && w.high + 0.3f > low && w.low - 0.1f < high; });
            };
            const float roof = Base(face.high);
            const float head = roof - 0.1f;
            // A pipe near each end of a wall, and every so far along a long one
            if (face.to - face.from > 5.0f)
            {
                const int pipes = 1 + static_cast<int>((face.to - face.from) / 16.0f);
                for (int i = 0; i <= pipes; ++i)
                {
                    const float wanted = glm::mix(face.from + 0.7f, face.to - 0.7f, static_cast<float>(i) / static_cast<float>(pipes));
                    for (int step = 0; step < 14; ++step)
                    {
                        const float a = wanted + (step % 2 == 0 ? 0.25f : -0.25f) * static_cast<float>((step + 1) / 2);
                        if (!clear(a, 0.2f, ground, roof))
                        {
                            continue;
                        }
                        Hang(face, "wall_pipe_head", a, head);
                        const int lengths = std::max(face.high - layout.ground, 1);
                        const float each = (head - ground - 0.38f) / static_cast<float>(lengths);
                        for (int k = 0; k < lengths; ++k)
                        {
                            Hang(face, "wall_pipe", a, ground + 0.38f + each * static_cast<float>(k), {1.0f, each / kStorey, 1.0f});
                        }
                        Hang(face, "wall_pipe_shoe", a, ground);
                        if (!look.snowed)
                        {
                            Hang(face, "wall_pipe_slab", a, ground);
                        }
                        hung.emplace_back(a - 0.35f, a + 0.35f);
                        break;
                    }
                }
            }
            for (int f = layout.ground; f < face.high; ++f)
            {
                const int things = static_cast<int>((face.to - face.from) / 14.0f + random.Unit());
                for (int i = 0; i < things; ++i)
                {
                    const float a = random.Range(face.from + 1.0f, std::max(face.to - 1.0f, face.from + 1.0f));
                    const bool cooler = random.Unit() < 0.45f;
                    const float y = Base(f) + (cooler ? 2.5f : 2.42f);
                    if (clear(a, cooler ? 0.62f : 0.6f, y - 0.4f, y + 0.72f))
                    {
                        Hang(face, cooler ? "wall_cooler" : "wall_louvre", a, y);
                        hung.emplace_back(a - 0.75f, a + 0.75f);
                    }
                }
            }
        }
        if (hooded)
        {
            for (const FacilityOutside::Window& window : windows)
            {
                if (!window.tall)
                {
                    const Face face = FaceOf(window.side, window.line, window.bay, window.bay + 1, window.floor, window.floor + 1);
                    Hang(face, "wall_hood", (window.a + window.b) * 0.5f, window.high + 0.008f, {window.b - window.a, 1.0f, 1.0f});
                }
            }
        }
    }

    // On the roofs
    void Roof(Random& random)
    {
        const FacilityLayout::Outside& look = layout.outside;
        const int w = layout.width;
        const int d = layout.depth;
        // Which cells are free to put something on
        std::vector<bool> free(static_cast<size_t>(w * d), false);
        for (int z = 0; z < d; ++z)
        {
            for (int x = 0; x < w; ++x)
            {
                const int h = layout.Height(x, z);
                bool middle = h > layout.ground && !layout.Skylit(x, z); // Not on a buried part's earth
                for (int dz = -1; dz <= 1 && middle; ++dz)
                {
                    for (int dx = -1; dx <= 1 && middle; ++dx)
                    {
                        middle = layout.Height(x + dx, z + dz) == h && !layout.Skylit(x + dx, z + dz);
                    }
                }
                free[static_cast<size_t>(z * w + x)] = middle;
            }
        }
        const auto taken = [&](int x0, int z0, int x1, int z1)
        {
            for (int z = std::max(z0, 0); z <= std::min(z1, d - 1); ++z)
            {
                for (int x = std::max(x0, 0); x <= std::min(x1, w - 1); ++x)
                {
                    free[static_cast<size_t>(z * w + x)] = false;
                }
            }
        };
        // Free, and all one roof
        const auto isFree = [&](int x0, int z0, int x1, int z1)
        {
            if (x0 < 0 || z0 < 0 || x1 >= w || z1 >= d)
            {
                return false;
            }
            const int h = layout.Height(x0, z0);
            for (int z = z0; z <= z1; ++z)
            {
                for (int x = x0; x <= x1; ++x)
                {
                    if (!free[static_cast<size_t>(z * w + x)] || layout.Height(x, z) != h)
                    {
                        return false;
                    }
                }
            }
            return true;
        };
        // A free spot `cw` by `cd` cells, somewhere on a roof
        const auto find = [&](int cw, int cd, glm::ivec2& at)
        {
            for (int attempt = 0; attempt < 80; ++attempt)
            {
                const glm::ivec2 tried{random.Int(1, std::max(1, w - 1 - cw)), random.Int(1, std::max(1, d - 1 - cd))};
                if (isFree(tried.x, tried.y, tried.x + cw - 1, tried.y + cd - 1))
                {
                    at = tried;
                    return true;
                }
            }
            return false;
        };
        const auto middleOf = [&](glm::ivec2 at, int cw, int cd)
        {
            return glm::vec3(X(static_cast<float>(at.x) + static_cast<float>(cw) * 0.5f), Base(layout.Height(at.x, at.y)),
                             Z(static_cast<float>(at.y) + static_cast<float>(cd) * 0.5f));
        };

        // One of the roof's models (roof.py), its foot at `foot`
        const auto model = [&](const char* name, const glm::vec3& foot, float yaw = 0.0f, float scale = 1.0f)
        {
            FacilityMap::Dressing dressing;
            dressing.form = Form::Model;
            dressing.text = name;
            dressing.centre = foot;
            dressing.size = glm::vec3(scale);
            dressing.rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            dressing.seen = 260.0f;
            out.dressing.push_back(dressing);
        };
        const auto quarter = [&] { return static_cast<float>(random.Int(0, 3)) * glm::half_pi<float>(); };

        // An observatory's dome, on a drum
        if (look.dome)
        {
            const float radius = std::clamp(static_cast<float>(std::min(w, d)) * kCell * 0.18f, 4.0f, 8.0f);
            const int span = static_cast<int>(std::ceil(radius * 2.0f / kCell)) + 1;
            glm::ivec2 best{-1};
            float bestScore = -1.0e9f;
            for (int z = 0; z + span <= d; ++z)
            {
                for (int x = 0; x + span <= w; ++x)
                {
                    if (!isFree(x, z, x + span - 1, z + span - 1))
                    {
                        continue;
                    }
                    const float off = glm::length(glm::vec2(static_cast<float>(x) + static_cast<float>(span) * 0.5f - static_cast<float>(w) * 0.5f,
                                                            static_cast<float>(z) + static_cast<float>(span) * 0.5f - static_cast<float>(d) * 0.5f));
                    const float score = static_cast<float>(layout.Height(x, z)) * 100.0f - off;
                    if (score > bestScore)
                    {
                        bestScore = score;
                        best = {x, z};
                    }
                }
            }
            if (best.x >= 0)
            {
                const glm::vec3 middle = middleOf(best, span, span);
                model("roof_dome", middle, quarter(), radius / 6.0f);
                Felt(middle + glm::vec3(0.0f, 0.7f + radius * 0.4f, 0.0f), glm::vec3(radius * 1.6f, 1.4f + radius * 0.8f, radius * 1.6f));
                taken(best.x - 1, best.y - 1, best.x + span, best.y + span);
            }
        }
        // Air handling plant
        for (int i = 0; i < look.units; ++i)
        {
            const bool wide = random.Unit() < 0.4f;
            glm::ivec2 at;
            if (!find(wide ? 2 : 1, 1, at))
            {
                break;
            }
            const glm::vec3 middle = middleOf(at, wide ? 2 : 1, 1);
            model(wide ? "roof_unit_b" : "roof_unit_a", middle, random.Unit() < 0.5f ? 0.0f : glm::pi<float>());
            Felt(middle + glm::vec3(0.0f, wide ? 0.82f : 0.77f, 0.0f), wide ? glm::vec3(4.4f, 1.64f, 1.7f) : glm::vec3(2.2f, 1.54f, 1.5f));
            taken(at.x - 1, at.y - 1, at.x + (wide ? 2 : 1), at.y + 1);
        }
        // The way up onto it, and ducts from one part of it to another
        if (glm::ivec2 at; look.roofing && !look.dome && find(1, 1, at))
        {
            const glm::vec3 foot = middleOf(at, 1, 1);
            model("roof_hatch", foot, quarter());
            Felt(foot + glm::vec3(0.0f, 0.24f, 0.0f), {1.25f, 0.48f, 1.25f});
            taken(at.x - 1, at.y - 1, at.x + 1, at.y + 1);
        }
        for (int i = 0; i < (look.units + 1) / 2; ++i)
        {
            const bool turned = random.Unit() < 0.5f;
            glm::ivec2 at;
            if (!find(turned ? 1 : 3, turned ? 3 : 1, at))
            {
                break;
            }
            const glm::vec3 middle = middleOf(at, turned ? 1 : 3, turned ? 3 : 1);
            model("roof_duct", middle, turned ? glm::half_pi<float>() : 0.0f);
            Felt(middle + glm::vec3(0.0f, 0.5f, 0.0f), turned ? glm::vec3(0.6f, 1.0f, 4.5f) : glm::vec3(4.5f, 1.0f, 0.6f));
            taken(at.x - 1, at.y - 1, at.x + (turned ? 1 : 3), at.y + (turned ? 3 : 1));
        }
        // Vents, each building's of a kind or two
        for (int i = 0; i < look.vents; ++i)
        {
            glm::ivec2 at;
            if (!find(1, 1, at))
            {
                break;
            }
            const glm::vec3 foot = middleOf(at, 1, 1) + glm::vec3(random.Range(-0.6f, 0.6f), 0.0f, random.Range(-0.6f, 0.6f));
            const int kind = random.Int(0, 2);
            model(kind == 0 ? "roof_vent" : kind == 1 ? "roof_turbine" : "roof_gooseneck", foot, quarter());
            Felt(foot + glm::vec3(0.0f, 0.55f, 0.0f), glm::vec3(kind == 2 ? 0.52f : 0.42f, 1.1f, kind == 2 ? 0.52f : 0.42f));
            taken(at.x, at.y, at.x, at.y);
        }
        // Exhaust stacks
        for (int i = 0; i < look.stacks; ++i)
        {
            glm::ivec2 at;
            if (!find(1, 1, at))
            {
                break;
            }
            const glm::vec3 foot = middleOf(at, 1, 1);
            model("roof_stack", foot, quarter());
            Felt(foot + glm::vec3(0.0f, 4.11f, 0.0f), {0.68f, 7.78f, 0.68f});
            Felt(foot + glm::vec3(0.0f, 0.11f, 0.0f), {1.7f, 0.22f, 1.7f});
            taken(at.x - 1, at.y - 1, at.x + 1, at.y + 1);
        }
        // Rows of solar panels, the same as stand in a field
        if (look.solar)
        {
            constexpr float kBay = 4.0f;
            constexpr float kLean = 28.0f * glm::pi<float>() / 180.0f;
            const int rows = std::clamp(d / 6, 1, 4);
            const int run = std::clamp(w / 4, 2, 7);
            const int bays = std::max(1, static_cast<int>(static_cast<float>(run) * kCell / kBay));
            for (int r = 0; r < rows; ++r)
            {
                glm::ivec2 at;
                if (!find(run, 1, at))
                {
                    break;
                }
                const glm::vec3 middle = middleOf(at, run, 1);
                for (int k = 0; k < bays; ++k)
                {
                    const glm::vec3 foot = middle + glm::vec3((static_cast<float>(k) - static_cast<float>(bays - 1) * 0.5f) * kBay, 0.0f, 0.0f);
                    model("solar_bay", foot);
                    // Low and high halves of it, to walk round
                    for (const float s : {-1.0f, 1.0f})
                    {
                        const float z = s * 0.72f;
                        const float high = 1.41f - std::sin(kLean) * z;
                        Felt(foot + glm::vec3(0.0f, high * 0.5f, z), {kBay, high, 1.44f});
                    }
                }
                taken(at.x - 1, at.y - 1, at.x + run, at.y + 1);
            }
        }
        // A mast
        if (look.antenna)
        {
            glm::ivec2 at;
            if (find(1, 1, at))
            {
                const glm::vec3 foot = middleOf(at, 1, 1);
                model("roof_mast", foot, quarter());
                Felt(foot + glm::vec3(0.0f, 0.1f, 0.0f), {1.0f, 0.2f, 1.0f});
                Felt(foot + glm::vec3(0.0f, 3.4f, 0.0f), {0.34f, 6.4f, 0.34f});
                taken(at.x - 1, at.y - 1, at.x + 1, at.y + 1);
            }
        }
        // Dish aerials, all turned to the same part of the sky
        const float sky = random.Range(0.0f, glm::two_pi<float>());
        for (int i = 0; i < look.dishes; ++i)
        {
            glm::ivec2 at;
            if (!find(2, 2, at))
            {
                break;
            }
            const glm::vec3 middle = middleOf(at, 2, 2);
            model("roof_dish", middle, sky);
            Felt(middle + glm::vec3(0.0f, 0.7f, 0.0f), {1.6f, 1.4f, 1.6f});
            taken(at.x - 1, at.y - 1, at.x + 2, at.y + 2);
        }
    }
};

} // namespace

void Dress(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    Builder builder{layout, out};
    // Inside another's shell, only the frames of its ways out
    if (!layout.outside.standalone)
    {
        builder.Entrances();
        return;
    }
    for (const FacilityLayout::OuterWall& wall : layout.OuterWalls())
    {
        if (wall.high <= layout.ground)
        {
            continue; // A buried part's, under its earth
        }
        const Face face = builder.FaceOf(wall.side, wall.line, wall.from, wall.to, wall.low, wall.high);
        builder.Lines(face);
    }
    builder.Glaze();
    builder.Corners();
    builder.Entrances();
    Random random((static_cast<uint64_t>(layout.seed) << 20) ^ 0x0D7051DEull);
    builder.Roof(random);
    Random hung((static_cast<uint64_t>(layout.seed) << 20) ^ 0x41F1C5ull);
    builder.Fixtures(hung);
    Random worn((static_cast<uint64_t>(layout.seed) << 20) ^ 0x3EA7E2ull);
    builder.Wear(worn);
    if (layout.outside.subsea)
    {
        builder.Subsea(random);
    }
}

std::vector<Window> Windows(const FacilityLayout& layout)
{
    FacilityMap::Blueprint unused;
    return Builder{layout, unused}.Plan();
}

void Glaze(const FacilityLayout& layout, FacilityMap::Blueprint& out) { Builder{layout, out}.Glaze(); }

// A pipe's bend
MeshData PipeBend(float radius, float thick, float turn)
{
    constexpr int kAlong = 12;
    constexpr int kAround = 16;
    const float side = turn < 0.0f ? -1.0f : 1.0f;
    MeshData mesh;
    for (int i = 0; i <= kAlong; ++i)
    {
        const float a = static_cast<float>(i) / static_cast<float>(kAlong) * glm::half_pi<float>();
        // The middle of the pipe round the bend, and across it, flat
        const glm::vec3 middle{-radius + radius * std::sin(a), 0.0f, radius - radius * std::cos(a)};
        const glm::vec3 across{-std::sin(a), 0.0f, std::cos(a)};
        for (int k = 0; k <= kAround; ++k)
        {
            const float b = static_cast<float>(k) / static_cast<float>(kAround) * glm::two_pi<float>();
            const glm::vec3 out = across * std::cos(b) + glm::vec3(0.0f, 1.0f, 0.0f) * std::sin(b);
            MeshVertex vertex;
            vertex.position = middle + out * (thick * 0.5f);
            vertex.normal = out;
            vertex.position.z *= side;
            vertex.normal.z *= side;
            vertex.uv = {static_cast<float>(k) / static_cast<float>(kAround) * thick * 3.1416f, a * radius};
            mesh.vertices.push_back(vertex);
        }
    }
    const int stride = kAround + 1;
    for (int i = 0; i < kAlong; ++i)
    {
        for (int k = 0; k < kAround; ++k)
        {
            const auto a = static_cast<uint32_t>(i * stride + k);
            const auto c = a + static_cast<uint32_t>(stride);
            // Mirrored, the other way round
            if (side < 0.0f)
            {
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, c, a + 1, c + 1, c});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {a, c, a + 1, a + 1, c, c + 1});
            }
        }
    }
    return mesh;
}
MeshData Dish(float radius, float depth, int segments)
{
    // A bowl, deepest in its middle
    const int rings = std::max(4, segments / 3);
    MeshData mesh;
    for (int face = 0; face < 2; ++face)
    {
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        const float facing = face == 0 ? 1.0f : -1.0f;
        for (int ring = 0; ring <= rings; ++ring)
        {
            const float r = static_cast<float>(ring) / static_cast<float>(rings);
            const float y = depth * (r * r - 1.0f);
            const float slope = 2.0f * depth * r / radius; // up the bowl, a metre out
            for (int segment = 0; segment <= segments; ++segment)
            {
                const float u = static_cast<float>(segment) / static_cast<float>(segments);
                const float theta = u * glm::two_pi<float>();
                const glm::vec3 out{std::sin(theta), 0.0f, std::cos(theta)};
                const glm::vec3 normal = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) - out * slope) * facing;
                mesh.vertices.push_back(MeshVertex{out * (radius * r) + glm::vec3(0.0f, y, 0.0f), normal, {u * radius * 2.0f, r * radius}});
            }
        }
        const int stride = segments + 1;
        for (int ring = 0; ring < rings; ++ring)
        {
            for (int segment = 0; segment < segments; ++segment)
            {
                const auto i0 = first + static_cast<uint32_t>(ring * stride + segment);
                const auto i1 = i0 + static_cast<uint32_t>(stride);
                if (face == 0)
                {
                    if (ring != 0)
                    {
                        mesh.indices.insert(mesh.indices.end(), {i0, i1, i0 + 1});
                    }
                    mesh.indices.insert(mesh.indices.end(), {i0 + 1, i1, i1 + 1});
                }
                else
                {
                    if (ring != 0)
                    {
                        mesh.indices.insert(mesh.indices.end(), {i0, i0 + 1, i1});
                    }
                    mesh.indices.insert(mesh.indices.end(), {i0 + 1, i1 + 1, i1});
                }
            }
        }
    }
    return mesh;
}

MeshData Pane(float wide, float high)
{
    MeshData mesh;
    const float x = wide * 0.5f;
    const float y = high * 0.5f;
    const glm::vec3 normal{0.0f, 0.0f, -1.0f};
    mesh.vertices.push_back(MeshVertex{{x, -y, 0.0f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-x, -y, 0.0f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-x, y, 0.0f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{x, y, 0.0f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

} // namespace FacilityOutside

} // namespace pred
