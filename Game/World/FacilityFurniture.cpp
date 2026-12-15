#include "Game/World/FacilityFurniture.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{

namespace FacilityFurniture
{

namespace
{

using Kind = FacilityMap::Piece::Kind;
using Form = FacilityMap::Dressing::Form;
using Fitting = FacilityLayout::Fitting;

// One piece of furnishing, drawn in its own frame: its foot's middle at the origin, across along x, its back (against the
// wall, if it stands against one) towards +z and its front towards -z, up along y.
struct Maker
{
    FacilityMap::Blueprint& out;
    glm::vec3 foot{0.0f};
    glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;

    void Add(Form form, Kind kind, const glm::vec3& centre, const glm::vec3& size, const glm::quat& local = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        FacilityMap::Dressing dressing;
        dressing.form = form;
        dressing.kind = kind;
        dressing.centre = foot + turn * centre;
        dressing.size = size;
        dressing.rotation = turn * local;
        out.furnishing.push_back(dressing);
    }
    // A box between two corners, in its own frame.
    void Box(Kind kind, const glm::vec3& lo, const glm::vec3& hi) { Add(Form::Box, kind, (lo + hi) * 0.5f, glm::max(hi - lo, glm::vec3(0.001f))); }
    // One of the props modelled for it (PropKit), its foot at `at`, turned about its own upright.
    void Model(const char* name, const glm::vec3& at = glm::vec3(0.0f), float turned = 0.0f, const glm::vec3& scale = glm::vec3(1.0f))
    {
        Add(Form::Model, Kind::Furniture, at, scale, glm::angleAxis(turned, glm::vec3(0.0f, 1.0f, 0.0f)));
        out.furnishing.back().text = name;
    }
    // Something growing, as it grows outside (Form::Shrub, Tuft, Sprig): its foot at `at`, about `size` across, its green.
    void Grows(Form form, const glm::vec3& at, const glm::vec3& size, const glm::vec3& green, uint32_t seed)
    {
        Add(form, Kind::Leaf, at, size);
        out.furnishing.back().tint = green;
        out.furnishing.back().shape = seed;
    }
    // What somebody walks into: a box between two corners, in its own frame.
    void Solid(const glm::vec3& lo, const glm::vec3& hi)
    {
        FacilityMap::Piece solid;
        solid.kind = Kind::Furniture;
        solid.centre = foot + turn * ((lo + hi) * 0.5f);
        solid.size = hi - lo;
        solid.yaw = yaw;
        out.pieces.push_back(solid);
    }
};

uint32_t Mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u);
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    return h;
}

// Draws of its own for one fitting.
struct Draws
{
    uint32_t roll;
    float Unit()
    {
        roll = Mix(roll, 0x9E37u);
        return static_cast<float>(roll & 0xFFFFu) / 65536.0f;
    }
    bool Chance(float p) { return Unit() < p; }
    int Of(int count) { return static_cast<int>(Unit() * static_cast<float>(count)); }
};

using Purpose = FacilityLayout::Purpose;
using Condition = FacilityLayout::Condition;

// What there is round a fitting: what its room is for, what has become of the building, and how far to either side of it there is floor
// to stand something on (from its middle: -x, +x) -- to the side walls of its cell, or on into the next cell where that is the same
// room's and what stands in it keeps to its own.
struct Round
{
    Purpose purpose = Purpose::None;
    Condition condition = Condition::Kept;
    glm::vec2 side{0.0f};
    bool wall = true;   // stands against a wall
    bool inner = true;  // which is one inside the building, with no window in it
    bool afloat = false; // in the water, whatever is loose washed away
};

// What is kept on shelves, from `x0` to `x1` at `y`, in a run of cartons, boxes and tins with gaps in it.
void Stock(Maker& m, float x0, float x1, float y, float deep, Draws& draw)
{
    struct Thing
    {
        const char* name;
        glm::vec3 size;
        int often;
        bool stacks;
    };
    static constexpr Thing kThings[] = {
        {"carton_a", {0.4f, 0.28f, 0.3f}, 5, true}, {"carton_b", {0.3f, 0.2f, 0.3f}, 4, true},    {"tote", {0.57f, 0.275f, 0.41f}, 3, true},
        {"toolbox", {0.49f, 0.26f, 0.24f}, 1, false}, {"jerrycan", {0.34f, 0.46f, 0.17f}, 1, false}, {"cans", {0.36f, 0.15f, 0.3f}, 2, false},
        {"sacks", {0.64f, 0.27f, 0.47f}, 1, false},
    };
    int all = 0;
    for (const Thing& thing : kThings)
    {
        all += thing.often;
    }
    float x = x0 + 0.02f + draw.Unit() * 0.1f;
    while (x < x1 - 0.3f)
    {
        if (draw.Chance(0.24f))
        {
            x += 0.2f + draw.Unit() * 0.35f;
            continue;
        }
        int at = draw.Of(all);
        const Thing* thing = kThings;
        while (at >= thing->often)
        {
            at -= thing->often;
            ++thing;
        }
        if (x + thing->size.x > x1)
        {
            break;
        }
        const float z = draw.Unit() * std::max(deep - 0.04f - thing->size.z, 0.0f) - std::max(deep - 0.04f - thing->size.z, 0.0f) * 0.5f;
        const float crooked = (draw.Unit() - 0.5f) * 0.1f;
        m.Model(thing->name, {x + thing->size.x * 0.5f, y, z}, crooked);
        if (thing->stacks && draw.Chance(0.4f))
        {
            m.Model(thing->name, {x + thing->size.x * 0.5f, y + thing->size.y + 0.001f, z}, crooked + (draw.Unit() - 0.5f) * 0.2f);
        }
        x += thing->size.x + 0.03f + draw.Unit() * 0.08f;
    }
}

// A fitting drawn. What it is felt as where that is not its kind's (Solids): `solid`, in its frame.
void Build(Maker& m, Fitting kind, const Round& round, Draws& draw, std::pair<glm::vec3, glm::vec3>* solid, bool* felt)
{
    const glm::vec3 size = FacilityLayout::FittingSize(kind);
    const float w = size.x;
    const float back = size.y * 0.5f;
    const bool kept = round.condition == Condition::Kept;
    switch (kind)
    {
    case Fitting::Reception: m.Model("reception"); break;
    case Fitting::Seat:
        if (round.purpose == Purpose::DiveLocker)
        {
            m.Model("bench");
            *solid = {{-0.7f, 0.0f, -0.18f}, {0.7f, 0.46f, 0.18f}};
            *felt = true;
        }
        else if (!round.afloat && std::min(-round.side.x, round.side.y) > 1.0f && draw.Chance(0.45f))
        {
            m.Model("sofa", {0.0f, 0.0f, back - 0.46f});
            *solid = {{-0.99f, 0.0f, back - 0.9f}, {0.99f, 0.82f, back - 0.02f}};
            *felt = true;
        }
        else
        {
            m.Model("seat");
        }
        break;
    case Fitting::PlantPot:
        // (Growing in it, a shrub of leafy sprays as the land's are: Form::Shrub, well watered.)
        m.Model("plant_pot");
        m.Grows(Form::Shrub, {0.0f, 0.38f, 0.0f}, {0.85f, 1.0f, 0.85f}, {0.36f, 0.56f, 0.26f}, draw.roll);
        break;
    case Fitting::Noticeboard: m.Model("noticeboard", {0.0f, 0.0f, 0.0f}); break;
    case Fitting::Desk:
    {
        static constexpr const char* kDesks[] = {"desk_a", "desk_b", "desk_c"};
        m.Model(kDesks[draw.Of(3)]);
        break;
    }
    case Fitting::Cabinet: m.Model(round.purpose == Purpose::Office || round.purpose == Purpose::Control ? (draw.Chance(0.75f) ? "cabinet_a" : "cabinet_b") : "cabinet_b"); break;
    case Fitting::Console: m.Model("console"); break;
    case Fitting::Wallscreen: m.Model("wallscreen"); break;
    case Fitting::LabBench: m.Model(draw.Chance(0.5f) ? "lab_bench_a" : "lab_bench_b"); break;
    case Fitting::FumeHood: m.Model("fume_hood"); break;
    case Fitting::Bed:
        // Made, slept in or stripped: made where somebody sees to it.
        m.Model(draw.Chance(kept ? 0.72f : 0.2f) ? "bed_a" : draw.Chance(kept ? 0.2f : 0.75f) ? "bed_b" : "bed_c");
        break;
    case Fitting::Bunk: m.Model(draw.Chance(kept ? 0.8f : 0.3f) ? "bunk_a" : "bunk_b"); break;
    case Fitting::Table: m.Model(draw.Chance(0.5f) ? "table_a" : "table_b"); break;
    case Fitting::Counter: m.Model(draw.Chance(0.5f) ? "counter_a" : "counter_b"); break;
    case Fitting::Cooker: m.Model("cooker"); break;
    case Fitting::Fridge: m.Model("fridge"); break;
    case Fitting::Basin: m.Model("basin"); break;
    case Fitting::Toilet: m.Model("toilet"); break;
    case Fitting::Shower: m.Model("shower"); break;
    case Fitting::MedBed: m.Model("med_bed"); break;
    case Fitting::Shelving:
        m.Model("shelving");
        for (const float y : {0.15f, 0.8f, 1.45f})
        {
            Stock(m, -w * 0.5f + 0.05f, w * 0.5f - 0.05f, y, size.y, draw);
        }
        break;
    case Fitting::Pallet:
    {
        static constexpr const char* kPallets[] = {"pallet_a", "pallet_b", "pallet_c"};
        m.Model(kPallets[draw.Of(3)]);
        break;
    }
    case Fitting::Workbench: m.Model("workbench"); break;
    case Fitting::Drum:
    {
        static constexpr const char* kDrums[] = {"drum_a", "drum_b", "drum_c"};
        m.Model(kDrums[draw.Of(3)], glm::vec3(0.0f), draw.Unit() * glm::two_pi<float>());
        break;
    }
    case Fitting::Generator: m.Model("generator"); break;
    case Fitting::Pump: m.Model("pump"); break;
    case Fitting::Rack: m.Model(draw.Chance(0.5f) ? "rack_a" : "rack_b"); break;
    case Fitting::Racking:
        // Two loads to a pair of beams, turned so that their long way goes across them.
        m.Model("racking");
        for (const float y : {0.2f, 1.35f})
        {
            for (const float x : {-0.5f, 0.5f})
            {
                if (draw.Chance(0.75f))
                {
                    static constexpr const char* kLoads[] = {"pallet_a", "pallet_b", "pallet_c"};
                    m.Model(kLoads[draw.Of(3)], {x, y, (draw.Unit() - 0.5f) * 0.06f}, glm::half_pi<float>() * (draw.Chance(0.5f) ? 1.0f : -1.0f), glm::vec3(0.94f));
                }
            }
        }
        break;
    case Fitting::Terminal: m.Model("terminal_bench"); break; // (nothing on it: what goes there is the mission's terminal)
    case Fitting::Mirror: break;                              // (Glass, as a basin's)
    case Fitting::SuitRack:
        // Diving suits hung from its rail side on, now and then one gone -- out in the water, or never put back -- helmets on the shelf.
        m.Model("suit_rack");
        for (int k = 0; k < 4; ++k)
        {
            if (draw.Chance(0.78f))
            {
                m.Model("dive_suit", {-0.54f + static_cast<float>(k) * 0.36f, 0.0f, back - 0.3f}, glm::half_pi<float>() + (draw.Unit() - 0.5f) * 0.5f);
            }
        }
        for (int k = 0; k < 4; ++k)
        {
            if (draw.Chance(0.7f))
            {
                m.Model("dive_helmet", {-0.54f + static_cast<float>(k) * 0.36f, 1.925f, back - 0.28f}, (draw.Unit() - 0.5f) * 0.8f);
            }
        }
        break;
    case Fitting::Chamber: m.Model("chamber"); break;
    case Fitting::Tank:
    {
        // Its glass, the light along its top, and something growing in the water under it.
        m.Model("tank");
        const float low = 0.725f;
        const float high = size.z - 0.09f;
        const float middle = (low + high) * 0.5f;
        m.Add(Form::Pane, Kind::Glazing, {0.0f, middle, -back + 0.018f}, {w - 0.04f, high - low, 1.0f});
        for (const float s : {-1.0f, 1.0f})
        {
            m.Add(Form::Pane, Kind::Glazing, {s * (w * 0.5f - 0.012f), middle, 0.0f}, {size.y - 0.04f, high - low, 1.0f}, glm::angleAxis(-s * glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)));
        }
        m.Box(Kind::Screen, {-w * 0.5f + 0.1f, high - 0.015f, -0.05f}, {w * 0.5f - 0.1f, high + 0.002f, 0.05f});
        for (int k = 0; k < 5; ++k)
        {
            const float x = -w * 0.5f + 0.25f + static_cast<float>(k) * (w - 0.5f) * 0.25f;
            m.Grows(Form::Sprig, {x, 0.76f, (draw.Unit() - 0.5f) * 0.35f}, {0.3f, 0.35f + 0.2f * draw.Unit(), 0.3f}, glm::vec3(0.12f, 0.28f + 0.1f * draw.Unit(), 0.14f), draw.roll);
        }
        break;
    }
    }
}

// What is stood beside it, where there is floor: a bin by a desk, gas bottles by a fume hood -- what a room in use gathers. No deeper
// than what it is beside, so that the way past is as it was.
void Beside(Maker& m, Fitting kind, const Round& round, Draws& draw)
{
    const glm::vec3 size = FacilityLayout::FittingSize(kind);
    const float back = size.y * 0.5f;
    // What is taken up either side so far, outward from the middle.
    glm::vec2 taken{size.x * 0.5f, size.x * 0.5f};
    const auto room = [&](int s) { return (s == 0 ? -round.side.x : round.side.y) - taken[s]; };
    // Something `wide` with its back to the wall, on the side with more room: false if there is none. Solid, if it stands in the way.
    const auto stand = [&](const char* name, float wide, float deep, float high, float gap = 0.06f, float turned = 0.0f) -> bool
    {
        const int s = room(0) > room(1) + 0.01f || (std::abs(room(0) - room(1)) <= 0.01f && draw.Chance(0.5f)) ? 0 : 1;
        if (room(s) < wide + gap)
        {
            return false;
        }
        const float x = (s == 0 ? -1.0f : 1.0f) * (taken[s] + gap + wide * 0.5f);
        taken[s] += gap + wide;
        // (The models against a wall have their backs at their own origin; what stands free, its middle.)
        const bool free = high < 0.0f;
        const float z = back - (free ? deep * 0.5f + 0.04f : 0.0f);
        m.Model(name, {x, 0.0f, z}, turned);
        if (deep > 0.25f)
        {
            m.Solid({x - wide * 0.5f, 0.0f, back - deep}, {x + wide * 0.5f, std::abs(high), back});
        }
        return true;
    };
    const auto hang = [&](const char* name, float wide) -> bool { return round.inner && stand(name, wide, 0.0f, 1.0f); };
    const bool hurried = round.condition == Condition::Hurried;
    // Papers let fall in front of where somebody worked, in a place left in a hurry or left to itself.
    const auto papers = [&]
    {
        if (!round.afloat && round.condition != Condition::Kept && round.condition != Condition::Burnt && draw.Chance(hurried ? 0.7f : 0.35f))
        {
            m.Model("papers_floor", {(draw.Unit() - 0.5f) * 1.2f, 0.0f, -back - 0.35f - 0.4f * draw.Unit()}, draw.Unit() * glm::two_pi<float>());
        }
    };
    // (What hangs on the wall is there whatever the water did; what stood on the floor is not.)
    if (round.afloat)
    {
        if (kind == Fitting::Cabinet || kind == Fitting::FumeHood || kind == Fitting::Workbench)
        {
            hang("extinguisher", 0.24f);
        }
        return;
    }
    switch (kind)
    {
    case Fitting::Desk:
        if (round.inner && round.purpose != Purpose::Quarters && draw.Chance(0.4f))
        {
            m.Model("whiteboard", {0.0f, 0.32f, back});
        }
        if (draw.Chance(0.75f))
        {
            stand("bin", 0.32f, 0.32f, -0.4f, 0.1f);
        }
        papers();
        break;
    case Fitting::Console:
        if (draw.Chance(0.5f))
        {
            stand("bin", 0.32f, 0.32f, -0.4f, 0.08f);
        }
        papers();
        break;
    case Fitting::Reception:
        if (round.inner)
        {
            m.Model("clock", {0.0f, 0.0f, back});
        }
        papers();
        break;
    case Fitting::Cabinet:
        if ((round.purpose == Purpose::Office || round.purpose == Purpose::Control) && draw.Chance(0.55f))
        {
            if (draw.Chance(0.5f) || !stand("cabinet_a", 0.9f, 0.6f, -1.4f, 0.01f))
            {
                stand("water_cooler", 0.32f, 0.34f, 1.4f);
            }
        }
        else if (round.purpose == Purpose::Plant || round.purpose == Purpose::PumpRoom)
        {
            stand("step_ladder", 0.5f, 0.45f, 1.9f);
        }
        if (round.purpose == Purpose::Medbay)
        {
            hang("first_aid", 0.4f);
        }
        else if (round.purpose == Purpose::Quarters)
        {
            hang("coats", 1.0f);
        }
        else if (draw.Chance(0.7f))
        {
            hang("extinguisher", 0.24f);
        }
        break;
    case Fitting::PlantPot:
        if (draw.Chance(round.purpose == Purpose::Mess ? 0.7f : 0.4f))
        {
            stand("vending", 0.92f, 0.82f, 1.85f, 0.12f);
        }
        stand("water_cooler", 0.32f, 0.34f, 1.4f, 0.15f);
        break;
    case Fitting::FumeHood:
        stand("gas_bottles", 0.62f, 0.28f, 1.5f);
        hang("extinguisher", 0.24f);
        break;
    case Fitting::LabBench:
        if (draw.Chance(0.4f))
        {
            stand("bin", 0.32f, 0.32f, -0.4f, 0.05f);
        }
        papers();
        break;
    case Fitting::Bed:
    case Fitting::Bunk:
        if (draw.Chance(0.3f))
        {
            hang("coats", 1.0f);
        }
        break;
    case Fitting::MedBed:
        // (Its drip stands on one side of it.)
        taken[1] += 0.25f;
        if (draw.Chance(0.75f))
        {
            stand("trolley", 0.84f, 0.5f, -0.95f, 0.08f);
        }
        hang("first_aid", 0.4f);
        break;
    case Fitting::Cooker:
        hang("extinguisher", 0.24f);
        stand("bin", 0.32f, 0.32f, -0.4f, 0.05f);
        break;
    case Fitting::Fridge:
        if (draw.Chance(0.6f))
        {
            stand("trolley", 0.84f, 0.5f, -0.95f, 0.1f);
        }
        break;
    case Fitting::Basin:
        stand("bin", 0.32f, 0.32f, -0.4f, 0.05f);
        if (round.purpose == Purpose::Washroom && draw.Chance(0.4f))
        {
            stand("mop_bucket", 0.5f, 0.4f, -1.3f, 0.1f);
        }
        break;
    case Fitting::Shelving:
        if (draw.Chance(0.35f))
        {
            stand("step_ladder", 0.46f, 0.45f, 1.9f, 0.02f);
        }
        break;
    case Fitting::Workbench:
        hang("extinguisher", 0.24f);
        stand("bin", 0.32f, 0.32f, -0.4f, 0.05f);
        break;
    case Fitting::Drum:
    {
        // Seldom one by itself.
        static constexpr const char* kDrums[] = {"drum_a", "drum_b", "drum_c"};
        for (int more = draw.Of(3); more > 0; --more)
        {
            stand(kDrums[draw.Of(3)], 0.6f, 0.6f, -0.9f, 0.03f, draw.Unit() * glm::two_pi<float>());
        }
        if (draw.Chance(0.4f))
        {
            stand("cable_reel", 0.36f, 0.6f, -0.6f, 0.08f);
        }
        break;
    }
    case Fitting::Pallet:
        if (round.wall && draw.Chance(0.5f))
        {
            stand("cone", 0.36f, 0.36f, -0.5f, 0.1f);
        }
        break;
    case Fitting::Seat:
        if (hurried && draw.Chance(0.5f))
        {
            m.Model("chair_fallen", {(draw.Unit() - 0.5f) * 0.8f, 0.0f, -back - 0.65f}, draw.Unit() * glm::two_pi<float>());
        }
        break;
    default: break;
    }
}

// A mirror's glass and what is round it: over a basin; or a wall's, as big as what the room is for wants (FacilityLayout::MirrorFace).
// The glass as it is fitted: from `lo` to `hi` across and up, its face at `front`.
struct Glass
{
    glm::vec2 lo;
    glm::vec2 hi;
    float front;
};
Glass Mirror(Maker& m, Fitting kind, Purpose purpose, float back)
{
    const glm::vec3 face = kind == Fitting::Basin ? glm::vec3(0.62f, 1.16f, 2.02f) : FacilityLayout::MirrorFace(purpose); // (across, its foot, its top)
    const float high = face.z - face.y;
    m.Model("mirror_frame", {0.0f, (face.y + face.z) * 0.5f, back}, 0.0f, {face.x, high, 1.0f});
    const Glass glass{{-face.x * 0.484f, face.y + high * 0.016f}, {face.x * 0.484f, face.z - high * 0.016f}, back - 0.02f};
    m.Box(Kind::Mirror, {glass.lo, glass.front}, {glass.hi, glass.front + 0.005f});
    if (kind == Fitting::Mirror && purpose == Purpose::Washroom)
    {
        m.Model("mirror_shelf", {0.0f, face.y - 0.09f, back}, 0.0f, {face.x * 0.95f, 1.0f, 1.0f});
    }
    return glass;
}

// How deep in the water what is light enough to float sits in it, from its foot up (metres) -- wood, and a drum with nothing in
// it -- or, below nought, what does not float at all: steel, porcelain, machinery, a pot of earth, on the floor whatever is over it.
float Draft(Fitting kind)
{
    switch (kind)
    {
    case Fitting::Seat: return 0.15f;   // a wooden bench seat
    case Fitting::Desk: return 0.5f;    // its top wood, its steel legs and what is on it holding it low
    case Fitting::Table: return 0.45f;  // and its benches with it
    case Fitting::Pallet: return 0.12f; // wood, what is stacked on it riding on it
    case Fitting::Drum: return 0.55f;   // empty, low in it
    default: return -1.0f;
    }
}

Round RoundOf(const FacilityLayout& layout, const FacilityLayout::Fitted& fitted)
{
    Round round;
    const glm::ivec2 cell{static_cast<int>(fitted.at.x), static_cast<int>(fitted.at.y)};
    const int room = layout.RoomAt(fitted.floor, cell.x, cell.y);
    round.purpose = room >= 0 ? layout.rooms[static_cast<size_t>(room)].purpose : Purpose::None;
    round.condition = layout.condition;
    round.wall = fitted.wall;
    round.afloat = layout.flooded >= fitted.floor;
    // Its own +z and +x, in cells.
    const glm::ivec2 behind{static_cast<int>(std::lround(std::sin(fitted.yaw))), static_cast<int>(std::lround(std::cos(fitted.yaw)))};
    const glm::ivec2 across{behind.y, -behind.x};
    const glm::ivec2 wall = cell + behind;
    round.inner = fitted.wall && layout.At(fitted.floor, wall.x, wall.y) != FacilityLayout::Cell::Outside;
    // (Nor a window inside.)
    const glm::ivec2 low = glm::min(cell, wall);
    round.inner = round.inner && std::none_of(layout.windows.begin(), layout.windows.end(), [&](const FacilityLayout::Window& window)
                                              { return window.floor == fitted.floor && window.cell == low && window.side == (behind.x != 0 ? 0 : 1); });
    const auto reach = [&](const glm::ivec2& next) { return layout.RoomAt(fitted.floor, next.x, next.y) == room ? 1.48f : 1.32f; };
    round.side = {-reach(cell - across), reach(cell + across)};
    return round;
}
} // namespace

// What a fitting is felt as, in its own frame (its foot's middle at the origin, its front -z): the boxes round what is there,
// not round the floor about it -- a desk and its chair apart, with the floor between them to walk on; a table and its benches;
// a reception counter, and its chair behind it, not the room behind it. Anything else the box it fills. None of them touching.
std::vector<std::pair<glm::vec3, glm::vec3>> Solids(Fitting kind)
{
    const glm::vec3 size = FacilityLayout::FittingSize(kind);
    const float w = size.x;
    const float back = size.y * 0.5f;
    switch (kind)
    {
    case Fitting::Desk:
        return {{{-w * 0.5f, 0.0f, back - 0.75f}, {w * 0.5f, 0.78f, back}}, {{-0.37f, 0.0f, -back + 0.02f}, {0.17f, 1.0f, back - 0.8f}}};
    case Fitting::Console:
        return {{{-w * 0.5f, 0.0f, back - 0.85f}, {w * 0.5f, 1.15f, back}}, {{-0.27f, 0.0f, -back}, {0.27f, 1.0f, back - 0.9f}}};
    case Fitting::Table:
        return {{{-w * 0.5f, 0.0f, -0.4f}, {w * 0.5f, 0.78f, 0.4f}},
                {{-w * 0.5f + 0.05f, 0.0f, -1.01f}, {w * 0.5f - 0.05f, 0.47f, -0.69f}},
                {{-w * 0.5f + 0.05f, 0.0f, 0.69f}, {w * 0.5f - 0.05f, 0.47f, 1.01f}}};
    case Fitting::Reception:
        return {{{-w * 0.5f - 0.03f, 0.0f, -back - 0.05f}, {w * 0.5f + 0.03f, 1.08f, -back + 0.85f}}, {{0.08f, 0.0f, -back + 0.97f}, {0.62f, 1.0f, -back + 1.53f}}};
    default:
        return {{{-w * 0.5f, 0.0f, -back}, {w * 0.5f, size.z, back}}};
    }
}

void Furnish(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    for (size_t i = 0; i < layout.fittings.size(); ++i)
    {
        const FacilityLayout::Fitted& fitted = layout.fittings[i];
        const glm::vec3 size = FacilityLayout::FittingSize(fitted.kind);
        Maker maker{out};
        // Against a wall, its back a hair off it (as what the plan puts against a wall stands); out in a room, on its cell.
        if (fitted.wall)
        {
            FacilityLayout::Placed placed;
            placed.floor = fitted.floor;
            placed.at = fitted.at;
            placed.yaw = fitted.yaw;
            maker.foot = FacilityMap::PlacedAgainstWall(layout, placed, size.y);
        }
        else
        {
            maker.foot = FacilityMap::ToWorld(layout, fitted.floor, fitted.at);
        }
        maker.turn = glm::angleAxis(fitted.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        maker.yaw = fitted.yaw;
        const Round round = RoundOf(layout, fitted);
        // In the water standing in a flooded building (FacilityLayout::flooded), what is light enough floats (Draft): lifted off the
        // floor, as low in the water as it sits, drifted off where it stood and tipped a little -- or, where the water is up to the
        // ceiling, pressed up under that.
        const float draft = Draft(fitted.kind);
        if (layout.flooded >= fitted.floor && draft >= 0.0f)
        {
            const float water = static_cast<float>(layout.flooded - fitted.floor) * FacilityLayout::kStorey + layout.floodDepth;
            const float bottom = std::min(water - draft, FacilityLayout::kClearHeight - 0.03f - size.z);
            if (bottom > 0.03f)
            {
                uint32_t roll = Mix(layout.seed, static_cast<uint32_t>(i) ^ 0xF10A7u);
                const auto unit = [&roll]
                {
                    roll = Mix(roll, 0x9E37u);
                    return static_cast<float>(roll & 0xFFFFu) / 65535.0f - 0.5f;
                };
                maker.foot += maker.turn * glm::vec3(unit() * 0.3f, bottom, -0.08f - (unit() + 0.5f) * 0.2f);
                maker.turn = glm::angleAxis(fitted.yaw + unit() * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                             glm::angleAxis(unit() * 0.12f, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(unit() * 0.12f, glm::vec3(0.0f, 0.0f, 1.0f));
            }
        }
        Draws draw{Mix(layout.seed, static_cast<uint32_t>(i))};
        std::pair<glm::vec3, glm::vec3> own;
        bool hasOwn = false;
        Build(maker, fitted.kind, round, draw, &own, &hasOwn);
        if (fitted.wall)
        {
            Beside(maker, fitted.kind, round, draw);
        }
        // A mirror in a building nobody looks after, cracked from where something hit it.
        if (fitted.kind == Fitting::Basin || fitted.kind == Fitting::Mirror)
        {
            const Glass glass = Mirror(maker, fitted.kind, round.purpose, size.y * 0.5f);
            const glm::vec2 lo = glass.lo;
            const glm::vec2 hi = glass.hi;
            uint32_t roll = Mix(layout.seed, static_cast<uint32_t>(i) ^ 0xC2ACu);
            const auto unit = [&roll]
            {
                roll = Mix(roll, 0x9E37u);
                return static_cast<float>(roll & 0xFFFFu) / 65535.0f;
            };
            if (layout.condition != Condition::Kept && unit() < 0.7f)
            {
                const glm::vec2 hit = glm::mix(lo, hi, glm::vec2(0.3f + 0.4f * unit(), 0.3f + 0.4f * unit()));
                // Each crack wanders out from there in short lengths, finer as it goes, and some fork.
                const auto crack = [&](auto&& self, glm::vec2 at, float turn, int lengths, float thick) -> void
                {
                    for (int k = 0; k < lengths; ++k)
                    {
                        turn += (unit() - 0.5f) * 0.75f;
                        const glm::vec2 next = glm::clamp(at + glm::vec2(std::cos(turn), std::sin(turn)) * (0.045f + 0.07f * unit()), lo, hi);
                        const glm::vec2 run = next - at;
                        const float reach = glm::length(run);
                        if (reach < 0.01f)
                        {
                            return;
                        }
                        maker.Add(Form::Box, Kind::Steel, {(at.x + next.x) * 0.5f, (at.y + next.y) * 0.5f, glass.front - 0.0006f},
                                  {reach + thick * 0.5f, thick, 0.0006f}, glm::angleAxis(std::atan2(run.y, run.x), glm::vec3(0.0f, 0.0f, 1.0f)));
                        at = next;
                        thick *= 0.86f;
                        if (lengths > 2 && unit() < 0.3f)
                        {
                            self(self, at, turn + (unit() < 0.5f ? -0.7f : 0.7f), lengths / 2, thick);
                        }
                    }
                };
                const int cracks = 4 + static_cast<int>(unit() * 3.0f);
                const float start = unit() * glm::two_pi<float>();
                for (int c = 0; c < cracks; ++c)
                {
                    crack(crack, hit, start + (static_cast<float>(c) + 0.6f * unit()) * glm::two_pi<float>() / static_cast<float>(cracks), 3 + static_cast<int>(unit() * 4.0f), 0.0022f);
                }
            }
        }
        // Felt as what it is made of (Solids), but what hangs on a wall, thin, which is not in anybody's way.
        if (hasOwn)
        {
            maker.Solid(own.first, own.second);
        }
        else if (size.y > 0.15f)
        {
            for (const auto& [lo, hi] : Solids(fitted.kind))
            {
                maker.Solid(lo, hi);
            }
        }
    }
}

} // namespace FacilityFurniture

} // namespace pred
