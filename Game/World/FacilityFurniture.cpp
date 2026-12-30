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

// One piece of furnishing, drawn in its own frame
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
    // A box between two corners, in its own frame
    void Box(Kind kind, const glm::vec3& lo, const glm::vec3& hi) { Add(Form::Box, kind, (lo + hi) * 0.5f, glm::max(hi - lo, glm::vec3(0.001f))); }
    // One of the props modelled for it (PropKit), its foot at `at`
    void Model(const char* name, const glm::vec3& at = glm::vec3(0.0f), float turned = 0.0f, const glm::vec3& scale = glm::vec3(1.0f))
    {
        Add(Form::Model, Kind::Furniture, at, scale, glm::angleAxis(turned, glm::vec3(0.0f, 1.0f, 0.0f)));
        out.furnishing.back().text = name;
    }
    // The same in a colour of its own, or carrying one of the building's pages (SitePrints)
    void Loose(const char* name, const glm::vec3& at, float turned, const glm::vec3& tint, uint32_t page = 0)
    {
        Model(name, at, turned);
        out.furnishing.back().tint = tint;
        out.furnishing.back().shape = page;
    }
    // Something growing, as it grows outside (Form::Shrub, Tuft, Sprig)
    void Grows(Form form, const glm::vec3& at, const glm::vec3& size, const glm::vec3& green, uint32_t seed)
    {
        Add(form, Kind::Leaf, at, size);
        out.furnishing.back().tint = green;
        out.furnishing.back().shape = seed;
    }
    // Somewhere to sit, the top of it at `at`, facing -z or turned from it
    void Seat(const glm::vec3& at, float turned = 0.0f)
    {
        out.seats.push_back({foot + turn * at, turn * glm::angleAxis(turned, glm::vec3(0.0f, 1.0f, 0.0f)), at.y});
    }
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

// Draws of its own for one fitting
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
    // Which of the building's pages something carries (SitePrints)
    uint32_t Page()
    {
        Unit();
        return (roll >> 7) | 0x80000000u;
    }
};

using Purpose = FacilityLayout::Purpose;
using Condition = FacilityLayout::Condition;

// What there is round a fitting
struct Round
{
    Purpose purpose = Purpose::None;
    Condition condition = Condition::Kept;
    glm::vec2 side{0.0f};
    int fitting = -1;   // which of the building's it is
    bool wall = true;   // stands against a wall
    bool inner = true;
    bool afloat = false; // in the water, whatever is loose washed away
    bool adrift = false; // with no weight
    bool hull = false;   // aboard a ship or a station
    bool hot = false;    // a drum that gives off radiation
};

// What is kept on shelves, from `x0` to `x1` at `y`, in a run of cartons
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

constexpr glm::vec3 kWhite{1.0f};
constexpr glm::vec3 kMugs[] = {glm::vec3(1.0f), {0.95f, 0.88f, 0.7f}, {0.16f, 0.3f, 0.5f}, {0.6f, 0.1f, 0.07f}, {0.2f, 0.42f, 0.3f}, {0.1f, 0.1f, 0.11f}, {0.85f, 0.6f, 0.12f}};
constexpr glm::vec3 kBinders[] = {{0.16f, 0.3f, 0.5f}, {0.4f, 0.41f, 0.43f}, {0.6f, 0.09f, 0.06f}, {0.2f, 0.42f, 0.3f}, {0.08f, 0.08f, 0.09f}, {0.9f, 0.62f, 0.1f}};
constexpr glm::vec3 kPins[] = {{0.75f, 0.09f, 0.06f}, {0.16f, 0.3f, 0.6f}, {1.0f, 0.72f, 0.08f}, {0.2f, 0.5f, 0.3f}, glm::vec3(1.0f)};

void Mug(Maker& m, const glm::vec3& at, Draws& draw, bool over = false) { m.Loose(over ? "set_mug_over" : "set_mug", at, draw.Unit() * glm::two_pi<float>(), kMugs[draw.Of(7)]); }
void Plates(Maker& m, const glm::vec3& at, int count)
{
    for (int i = 0; i < count; ++i)
    {
        m.Model("set_plate", at + glm::vec3(0.0f, static_cast<float>(i) * 0.0075f, 0.0f));
    }
}

// What is stood along a top from `x0` to `x1`, each about `z`, picked from `of`
enum class Put : uint8_t
{
    Lamp,
    Trays,
    Binders,
    Papers,
    Paper,
    Mug,
    Laptop,
    Microwave,
    Kettle,
    Jars,
    Board,
    Rack,
    Plates,
    Tray,
    Motor,
    Tin,
    Toolbox,
    Cans
};
void Along(Maker& m, float x0, float x1, float y, float z, std::vector<Put> of, float gaps, Draws& draw)
{
    const bool right = draw.Chance(0.5f); // Filled from either end
    float at = right ? x1 : x0;
    const auto room = [&] { return right ? at - x0 : x1 - at; };
    while (!of.empty() && room() > 0.1f)
    {
        if (draw.Chance(gaps))
        {
            at += (right ? -1.0f : 1.0f) * (0.1f + draw.Unit() * 0.22f);
            continue;
        }
        const auto pick = of.begin() + draw.Of(static_cast<int>(of.size()));
        const Put what = *pick;
        of.erase(pick);
        const int count = what == Put::Binders ? 2 + draw.Of(4) : what == Put::Jars ? 1 + draw.Of(4) : 1;
        float wide = 0.12f;
        switch (what)
        {
        case Put::Lamp: wide = 0.2f; break;
        case Put::Trays: wide = 0.28f; break;
        case Put::Binders: wide = 0.079f * static_cast<float>(count) + 0.01f; break;
        case Put::Papers: wide = 0.28f; break;
        case Put::Paper: wide = 0.26f; break;
        case Put::Mug: wide = 0.13f; break;
        case Put::Laptop: wide = 0.4f; break;
        case Put::Microwave: wide = 0.56f; break;
        case Put::Kettle: wide = 0.26f; break;
        case Put::Jars: wide = 0.115f * static_cast<float>(count); break;
        case Put::Board: wide = 0.42f; break;
        case Put::Rack: wide = 0.43f; break;
        case Put::Plates: wide = 0.26f; break;
        case Put::Tray: wide = 0.43f; break;
        case Put::Motor: wide = 0.5f; break;
        case Put::Tin: wide = 0.12f; break;
        case Put::Toolbox: wide = 0.5f; break;
        case Put::Cans: wide = 0.38f; break;
        }
        if (wide > room())
        {
            continue;
        }
        const float x = right ? at - wide * 0.5f : at + wide * 0.5f;
        at += right ? -wide - 0.025f : wide + 0.025f;
        const glm::vec3 spot{x, y, z};
        const float crooked = (draw.Unit() - 0.5f) * 0.36f;
        switch (what)
        {
        case Put::Lamp: m.Model("set_lamp", spot, crooked * 3.0f); break;
        case Put::Trays: m.Loose("set_trays", spot, crooked * 0.3f, kWhite, draw.Page()); break;
        case Put::Binders:
            for (int k = 0; k < count; ++k)
            {
                m.Loose("set_binder", {x - wide * 0.5f + 0.045f + 0.079f * static_cast<float>(k), y, z}, 0.0f, kBinders[draw.Of(6)], draw.Page());
            }
            break;
        case Put::Papers: m.Loose("set_papers", spot, crooked, kWhite, draw.Page()); break;
        case Put::Paper: m.Loose("set_paper", spot, crooked * 1.4f, kWhite, draw.Page()); break;
        case Put::Mug: Mug(m, spot, draw); break;
        case Put::Laptop: m.Model("set_laptop", spot, crooked * 0.6f); break;
        case Put::Microwave: m.Model("set_microwave", spot); break;
        case Put::Kettle: m.Model("set_kettle", spot, crooked * 2.0f); break;
        case Put::Jars:
            for (int k = 0; k < count; ++k)
            {
                static constexpr glm::vec3 kFilled[] = {{0.6f, 0.4f, 0.2f}, {0.9f, 0.85f, 0.7f}, {0.35f, 0.2f, 0.12f}, {0.5f, 0.2f, 0.1f}, {0.35f, 0.4f, 0.2f}};
                m.Loose("set_jar", {x - wide * 0.5f + 0.0575f + 0.115f * static_cast<float>(k), y, z + 0.03f * draw.Unit()}, 0.0f, kFilled[draw.Of(5)]);
            }
            break;
        case Put::Board: m.Model("set_board", spot, crooked); break;
        case Put::Rack:
        {
            m.Model("set_rack", spot, 0.0f);
            for (int k = 0; k < 8; ++k)
            {
                if (draw.Chance(0.5f))
                {
                    m.Model("set_plate_up", spot + glm::vec3(-0.157f + static_cast<float>(k) * 0.045f, 0.0f, 0.0f));
                }
            }
            break;
        }
        case Put::Plates: Plates(m, spot, 2 + draw.Of(9)); break;
        case Put::Tray: m.Model("set_tray", spot, crooked * 0.5f); break;
        case Put::Motor: m.Model("set_motor", spot - glm::vec3(0.08f, 0.0f, 0.0f), crooked); break;
        case Put::Tin: m.Model("set_tin", spot, crooked * 6.0f); break;
        case Put::Toolbox: m.Model("toolbox", spot, crooked * 0.4f); break;
        case Put::Cans: m.Model("cans", spot, crooked); break;
        }
    }
}

// A desk's top: where its chair is, what is worked on there, and what has gathered round it
void DeskTop(Maker& m, float chair, float front, float back, const Round& round, Draws& draw)
{
    constexpr float kTop = 0.748f;
    const bool two = draw.Chance(0.3f);
    const float screens = std::clamp(chair, -0.34f, 0.34f);
    float left = screens - 0.31f;
    float right = screens + 0.31f;
    if (draw.Chance(0.1f))
    {
        m.Model("set_laptop", {chair, kTop, front + 0.3f}, (draw.Unit() - 0.5f) * 0.4f);
        left = right = screens;
    }
    else if (two)
    {
        left = -0.58f;
        right = 0.52f;
        m.Loose("set_monitor", {-0.33f, kTop, back - 0.2f}, 0.16f, kWhite, draw.Page());
        m.Loose("set_monitor", {0.26f, kTop, back - 0.2f}, -0.16f, kWhite, draw.Page());
        m.Model("set_keys", {std::clamp(chair, -0.4f, 0.4f) - 0.02f, kTop, front + 0.2f});
    }
    else
    {
        m.Loose("set_monitor", {screens, kTop, back - 0.2f}, (draw.Unit() - 0.5f) * 0.2f, kWhite, draw.Page());
        m.Model("set_keys", {chair - 0.02f, kTop, front + 0.2f});
    }
    const std::vector<Put> behind{Put::Lamp, Put::Trays, Put::Binders, Put::Binders, Put::Mug, Put::Papers};
    Along(m, -0.72f, left, kTop, back - 0.2f, behind, 0.25f, draw);
    Along(m, right, 0.72f, kTop, back - 0.2f, behind, 0.25f, draw);
    const std::vector<Put> before{Put::Papers, Put::Paper, Put::Mug, Put::Paper};
    Along(m, -0.72f, chair - 0.26f, kTop, front + 0.19f, before, 0.35f, draw);
    Along(m, chair + 0.36f, 0.72f, kTop, front + 0.19f, before, 0.35f, draw);
    if (round.condition == Condition::Hurried && draw.Chance(0.5f))
    {
        Mug(m, {chair + (draw.Unit() - 0.5f) * 0.3f, kTop, front + 0.36f}, draw, true);
    }
}

// What is pinned to a noticeboard, the plan of the building among it
void Pinned(Maker& m, const Round& round, Draws& draw)
{
    constexpr float kFace = 0.004f;
    const auto pin = [&](const char* name, float x, float y, float askew, uint32_t page)
    {
        m.Loose(name, {x, y, kFace}, 0.0f, kPins[draw.Of(5)], page);
        FacilityMap::Dressing& last = m.out.furnishing.back();
        last.rotation = last.rotation * glm::angleAxis((draw.Unit() - 0.5f) * askew, glm::vec3(0.0f, 0.0f, 1.0f));
        last.fitting = round.fitting;
    };
    const bool left = draw.Chance(0.5f);
    pin("pin_plan", left ? -0.435f : 0.435f, 1.755f, 0.02f, 1u);
    // Three more along the top beside it, and five under
    const uint32_t first = draw.roll >> 4;
    uint32_t page = 0;
    const int safety = draw.Of(8);
    for (int slot = 0; slot < 8; ++slot)
    {
        const bool over = slot < 3;
        const float x = over ? (left ? 1.0f : -1.0f) * (-0.07f + static_cast<float>(slot) * 0.255f) : -0.53f + static_cast<float>(slot - 3) * 0.265f;
        const float y = (over ? 1.755f : 1.31f) + (draw.Unit() - 0.5f) * 0.05f;
        if (slot == safety)
        {
            pin("pin_safety", x, y, 0.06f, 1u);
        }
        else if (draw.Chance(0.6f))
        {
            pin("pin_page", x, y, 0.12f, (first + ++page) | 0x10000u);
        }
        else if (draw.Chance(0.75f))
        {
            const float off = 0.03f * (draw.Unit() - 0.5f);
            pin("pin_note", x + off, y + 0.065f, 0.3f, draw.Page());
            if (draw.Chance(0.6f))
            {
                pin("pin_note", x - off, y - 0.065f, 0.3f, draw.Page());
            }
        }
    }
}

// Hung on the board over a workbench
void Tools(Maker& m, float back, Draws& draw)
{
    const float z = back - 0.012f;
    const auto hang = [&](const char* name, float x, float y)
    {
        if (draw.Chance(0.8f))
        {
            m.Model(name, {x, y, z});
        }
    };
    hang("hung_spanners", -0.64f, 1.85f);
    hang("hung_drivers", -0.16f, 1.85f);
    hang("hung_hammer", 0.16f, 1.84f);
    hang("hung_saw", 0.5f, 1.5f);
    hang("hung_cable", 0.74f, 1.86f);
}

// What a machine has left to sell, its back at `at`
void Goods(Maker& m, const glm::vec3& at, Draws& draw)
{
    static constexpr const char* kCans[] = {"vend_can_a", "vend_can_b", "vend_can_c", "vend_can_d"};
    static constexpr const char* kPacks[] = {"vend_pack_a", "vend_pack_b", "vend_pack_c", "vend_pack_d"};
    const int from = draw.Of(4);
    const int wet = 2 + draw.Of(2);
    for (int shelf = 0; shelf < 5; ++shelf)
    {
        for (int column = 0; column < 6; ++column)
        {
            const bool can = shelf < wet;
            const char* what = (can ? kCans : kPacks)[(column / 2 + shelf + from) % 4];
            const int left = std::min(draw.Of(6), 3);
            for (int k = 0; k < left; ++k)
            {
                m.Model(what, at + glm::vec3(-0.335f + static_cast<float>(column) * 0.09f, 0.6315f + static_cast<float>(shelf) * 0.196f, -0.665f + static_cast<float>(k) * 0.09f),
                        (draw.Unit() - 0.5f) * (can ? 0.7f : 0.08f));
            }
        }
    }
}

// A fitting drawn
// A bed's sheets and blankets, one of a few washed-out shades
glm::vec3 Linen(Draws& draw)
{
    static constexpr std::array<glm::vec3, 4> kLinen{glm::vec3(1.0f), {0.85f, 0.9f, 1.0f}, {1.0f, 0.92f, 0.82f}, {0.88f, 0.95f, 0.86f}};
    return kLinen[static_cast<size_t>(draw.Of(4))];
}

void Build(Maker& m, Fitting kind, const Round& round, Draws& draw, std::pair<glm::vec3, glm::vec3>* solid, bool* felt)
{
    const glm::vec3 size = FacilityLayout::FittingSize(kind);
    const float w = size.x;
    const float back = size.y * 0.5f;
    const bool kept = round.condition == Condition::Kept;
    switch (kind)
    {
    case Fitting::Reception:
        m.Model("reception");
        if (!round.afloat)
        {
            Along(m, -1.0f, 0.02f, 0.745f, -back + 0.56f, {Put::Papers, Put::Mug, Put::Paper, Put::Papers, Put::Binders}, 0.3f, draw);
        }
        m.Seat({0.35f, 0.52f, -back + 1.27f});
        break;
    case Fitting::Seat:
        if (round.purpose == Purpose::DiveLocker)
        {
            m.Model("bench");
            *solid = {{-0.7f, 0.0f, -0.18f}, {0.7f, 0.46f, 0.18f}};
            *felt = true;
            m.Seat({-0.35f, 0.46f, -0.04f});
            m.Seat({0.35f, 0.46f, -0.04f});
        }
        else if (!round.afloat && !round.hull && round.purpose != Purpose::None && std::min(-round.side.x, round.side.y) > 1.0f && draw.Chance(0.45f))
        {
            // Its cloth and its pillows its own
            static constexpr std::array<glm::vec3, 5> kCloth{glm::vec3(1.0f), {1.0f, 0.85f, 0.65f}, {0.9f, 1.0f, 0.75f}, {1.0f, 0.75f, 0.55f}, {0.62f, 0.62f, 0.62f}};
            static constexpr std::array<glm::vec3, 5> kPillow{glm::vec3(1.0f, 0.75f, 0.4f), {0.55f, 0.7f, 0.85f}, {0.8f, 0.45f, 0.4f}, {0.75f, 0.8f, 0.6f}, glm::vec3(1.0f)};
            m.Loose("sofa", {0.0f, 0.0f, back - 0.46f}, 0.0f, kCloth[static_cast<size_t>(draw.Of(5))]);
            const int pillows = draw.Of(3);
            const float first = draw.Chance(0.5f) ? -1.0f : 1.0f;
            for (int k = 0; k < pillows; ++k)
            {
                const float side = k == 0 ? first : -first;
                m.Loose("sofa_pillow", {side * (0.5f + 0.06f * draw.Unit()), 0.6f, back - 0.46f + 0.04f}, -side * (0.21f + 0.15f * draw.Unit()),
                        kPillow[static_cast<size_t>(draw.Of(5))]);
            }
            *solid = {{-0.99f, 0.0f, back - 0.9f}, {0.99f, 0.82f, back - 0.02f}};
            *felt = true;
            m.Seat({-0.4f, 0.44f, back - 0.62f});
            m.Seat({0.4f, 0.44f, back - 0.62f});
        }
        else
        {
            static constexpr std::array<glm::vec3, 4> kSeats{glm::vec3(1.0f), {1.0f, 0.8f, 0.6f}, {0.85f, 1.0f, 0.8f}, {0.7f, 0.7f, 0.72f}};
            m.Loose("seat", glm::vec3(0.0f), 0.0f, kSeats[static_cast<size_t>(draw.Of(4))]);
            for (int k = 0; k < 3 && !round.afloat; ++k)
            {
                m.Seat({w * (static_cast<float>(k) - 1.0f) / 3.0f, 0.49f, -0.06f});
            }
        }
        break;
    case Fitting::PlantPot:
        m.Model("plant_pot");
        m.Grows(Form::Shrub, {0.0f, 0.38f, 0.0f}, {0.85f, 1.0f, 0.85f}, {0.36f, 0.56f, 0.26f}, draw.roll);
        break;
    case Fitting::Noticeboard:
        m.Model("noticeboard", {0.0f, 0.0f, 0.0f});
        Pinned(m, round, draw);
        break;
    case Fitting::Desk:
    {
        static constexpr const char* kDesks[] = {"desk_a", "desk_b", "desk_c"};
        static constexpr float kChairs[] = {-0.1f, 0.14f, -0.2f};
        const int which = draw.Of(3);
        m.Model(kDesks[which]);
        if (!round.afloat)
        {
            m.Seat({kChairs[which], 0.52f, -back + 0.31f}, glm::pi<float>());
            DeskTop(m, kChairs[which], back - 0.75f, back, round, draw);
        }
        break;
    }
    case Fitting::Cabinet:
        if ((round.purpose == Purpose::Office || round.purpose == Purpose::Control) && draw.Chance(0.75f))
        {
            m.Model("cabinet_a");
            *solid = {{-w * 0.5f, 0.0f, -back}, {w * 0.5f, 1.36f, back}};
            *felt = true;
        }
        else
        {
            m.Model("cabinet_b");
        }
        break;
    case Fitting::Console:
        m.Model("console");
        if (!round.afloat)
        {
            m.Seat({0.0f, 0.52f, -back + 0.29f}, glm::pi<float>());
        }
        break;
    case Fitting::Wallscreen: m.Model("wallscreen"); break;
    case Fitting::LabBench: m.Model(draw.Chance(0.5f) ? "lab_bench_a" : "lab_bench_b"); break;
    case Fitting::FumeHood: m.Model("fume_hood"); break;
    case Fitting::Bed:
        // Made, slept in or stripped
        m.Loose(draw.Chance(kept ? 0.72f : 0.2f) ? "bed_a" : draw.Chance(kept ? 0.2f : 0.75f) ? "bed_b" : "bed_c", glm::vec3(0.0f), 0.0f, Linen(draw));
        break;
    case Fitting::Bunk: m.Loose(draw.Chance(kept ? 0.8f : 0.3f) ? "bunk_a" : "bunk_b", glm::vec3(0.0f), 0.0f, Linen(draw)); break;
    case Fitting::Table:
        m.Model("table");
        if (!round.afloat)
        {
            // Where somebody sat, what they had, and what stands down the middle
            for (const float side : {-1.0f, 1.0f})
            {
                for (const float x : {-0.42f, 0.42f})
                {
                    const float turned = side < 0.0f ? 0.0f : glm::pi<float>();
                    const float askew = turned + (draw.Unit() - 0.5f) * 0.3f;
                    if (draw.Chance(0.32f))
                    {
                        m.Model("set_tray", {x, 0.755f, side * 0.21f}, askew);
                        if (draw.Chance(0.7f))
                        {
                            Mug(m, glm::vec3(x, 0.761f, side * 0.21f) + glm::angleAxis(askew, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(0.13f, 0.0f, 0.07f), draw);
                        }
                    }
                    else if (draw.Chance(0.3f))
                    {
                        Mug(m, {x + (draw.Unit() - 0.5f) * 0.3f, 0.755f, side * 0.2f}, draw, !kept && draw.Chance(0.4f));
                    }
                    else if (draw.Chance(0.14f))
                    {
                        m.Loose("set_paper", {x, 0.755f, side * 0.2f}, askew, kWhite, draw.Page());
                    }
                }
            }
            static constexpr glm::vec3 kSauces[] = {{0.6f, 0.09f, 0.06f}, {0.95f, 0.88f, 0.7f}, {0.9f, 0.6f, 0.08f}, {0.2f, 0.1f, 0.05f}};
            for (int k = draw.Of(4); k > 0; --k)
            {
                m.Loose("set_bottle", {-0.02f + static_cast<float>(k) * 0.07f, 0.755f, (draw.Unit() - 0.5f) * 0.05f}, 0.0f, kSauces[(k + draw.Of(2)) % 4]);
            }
            if (draw.Chance(0.2f))
            {
                m.Model("set_cards", {-0.1f, 0.755f, 0.0f}, draw.Unit() * 3.0f);
            }
        }
        for (const float side : {-1.0f, 1.0f})
        {
            for (const float x : {-0.42f, 0.42f})
            {
                if (!round.afloat)
                {
                    m.Seat({x, 0.465f, side * 0.85f}, side < 0.0f ? glm::pi<float>() : 0.0f);
                }
            }
        }
        break;
    case Fitting::Counter:
    {
        const bool sink = draw.Chance(0.5f);
        m.Model(sink ? "counter_a" : "counter_b");
        if (round.afloat)
        {
            break;
        }
        constexpr float kTop = 0.905f;
        if (sink)
        {
            m.Loose("set_bottle", {0.2f, kTop, 0.2f}, 0.0f, {0.2f, 0.42f, 0.3f});
            Along(m, 0.26f, 1.06f, kTop, 0.04f, {Put::Rack, Put::Plates, Put::Jars, Put::Tray, Put::Mug, Put::Mug, Put::Board}, 0.15f, draw);
        }
        else
        {
            Along(m, -1.04f, 1.04f, kTop, 0.05f, {Put::Microwave, Put::Kettle, Put::Jars, Put::Jars, Put::Board, Put::Plates, Put::Mug, Put::Mug, Put::Rack, Put::Tray}, 0.18f, draw);
        }
        break;
    }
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
    case Fitting::Workbench:
        m.Model("workbench");
        Tools(m, back, draw);
        if (!round.afloat)
        {
            Along(m, -0.94f, 0.5f, 0.9f, -0.05f, {Put::Motor, Put::Tin, Put::Papers, Put::Toolbox, Put::Cans, Put::Paper, Put::Mug}, 0.3f, draw);
        }
        break;
    case Fitting::Drum:
    {
        static constexpr const char* kDrums[] = {"drum_a", "drum_b", "drum_c"};
        const char* drum = kDrums[draw.Of(3)];
        const float turn = draw.Unit() * glm::two_pi<float>();
        m.Model(round.hot ? "drum_hot" : drum, glm::vec3(0.0f), round.hot ? (draw.Unit() - 0.5f) * 0.6f : turn);
        break;
    }
    case Fitting::Generator: m.Model("generator"); break;
    case Fitting::Pump: m.Model("pump"); break;
    case Fitting::Rack: m.Model(draw.Chance(0.5f) ? "rack_a" : "rack_b"); break;
    case Fitting::Racking:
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
    case Fitting::Terminal: m.Model("terminal_bench"); break; // Nothing on it
    case Fitting::Mirror: break;                              // Glass, as a basin's
    case Fitting::SuitRack:
        m.Model("suit_rack");
        for (const float x : {-0.36f, 0.36f})
        {
            if (draw.Chance(0.75f))
            {
                m.Model("gas_bottles", {x, 0.04f, back - 0.03f});
            }
            if (draw.Chance(0.7f))
            {
                m.Model("tote", {x, 1.925f, back - 0.24f}, (draw.Unit() - 0.5f) * 0.3f);
            }
        }
        break;
    case Fitting::Chamber: m.Model("chamber"); break;
    case Fitting::Tank:
    {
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

// What is stood beside it, where there is floor
void Beside(Maker& m, Fitting kind, const Round& round, Draws& draw)
{
    const glm::vec3 size = FacilityLayout::FittingSize(kind);
    const float back = size.y * 0.5f;
    // What is taken up either side so far, outward from the middle
    glm::vec2 taken{size.x * 0.5f, size.x * 0.5f};
    const auto room = [&](int s) { return (s == 0 ? -round.side.x : round.side.y) - taken[s]; };
    // Something `wide` with its back to the wall, on the side with more room
    const auto stand = [&](const char* name, float wide, float deep, float high, float gap = 0.06f, float turned = 0.0f) -> bool
    {
        const int s = room(0) > room(1) + 0.01f || (std::abs(room(0) - room(1)) <= 0.01f && draw.Chance(0.5f)) ? 0 : 1;
        if (room(s) < wide + gap)
        {
            return false;
        }
        const float x = (s == 0 ? -1.0f : 1.0f) * (taken[s] + gap + wide * 0.5f);
        taken[s] += gap + wide;
        // The models against a wall have their backs at their own origin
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
    // Papers let fall in front of where somebody worked
    const auto papers = [&]
    {
        if (!round.afloat && !round.adrift && round.condition != Condition::Kept && round.condition != Condition::Burnt && draw.Chance(hurried ? 0.3f : 0.1f))
        {
            m.Model("papers_floor", {(draw.Unit() - 0.5f) * 1.2f, 0.0f, -back - 0.35f - 0.4f * draw.Unit()}, draw.Unit() * glm::two_pi<float>());
        }
    };
    // What hangs on the wall is there whatever the water did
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
        else if (round.purpose != Purpose::Quarters && draw.Chance(0.7f))
        {
            hang("extinguisher", 0.24f);
        }
        break;
    case Fitting::PlantPot:
        if (draw.Chance(round.purpose == Purpose::Mess ? 0.7f : 0.4f) && stand("vending", 0.92f, 0.82f, 1.85f, 0.12f))
        {
            const FacilityMap::Dressing machine = m.out.furnishing.back();
            Goods(m, glm::inverse(m.turn) * (machine.centre - m.foot), draw);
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
    case Fitting::MedBed:
        // Its drip stands on one side of it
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
        // Seldom one by itself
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

// A mirror's glass and what is round it
struct Glass
{
    glm::vec2 lo;
    glm::vec2 hi;
    float front;
};
Glass Mirror(Maker& m, Fitting kind, Purpose purpose, float back)
{
    const glm::vec3 face = kind == Fitting::Basin ? glm::vec3(0.62f, 1.16f, 2.02f) : FacilityLayout::MirrorFace(purpose); // Across, its foot, its top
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

// How deep in the water what is light enough to float sits in it, from its foot up (metres)
float Draft(Fitting kind)
{
    switch (kind)
    {
    case Fitting::Seat: return 0.15f;   // a wooden bench seat
    case Fitting::Desk: return 0.5f;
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
    round.hull = layout.outside.hull;
    round.adrift = layout.outside.adrift;
    // Its own +z and +x, in cells
    const glm::ivec2 behind{static_cast<int>(std::lround(std::sin(fitted.yaw))), static_cast<int>(std::lround(std::cos(fitted.yaw)))};
    const glm::ivec2 across{behind.y, -behind.x};
    const glm::ivec2 wall = cell + behind;
    round.inner = fitted.wall && layout.At(fitted.floor, wall.x, wall.y) != FacilityLayout::Cell::Outside;
    // Nor a window inside
    const glm::ivec2 low = glm::min(cell, wall);
    round.inner = round.inner && std::none_of(layout.windows.begin(), layout.windows.end(), [&](const FacilityLayout::Window& window)
                                              { return window.floor == fitted.floor && window.cell == low && window.side == (behind.x != 0 ? 0 : 1); });
    const auto reach = [&](const glm::ivec2& next) { return layout.RoomAt(fitted.floor, next.x, next.y) == room ? 1.48f : 1.32f; };
    round.side = {-reach(cell - across), reach(cell + across)};
    return round;
}
} // namespace

// What a fitting is felt as, in its own frame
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
        return {{{-w * 0.5f, 0.0f, back - 0.85f}, {w * 0.5f, 0.86f, back}},
                {{-w * 0.5f, 0.86f, back - 0.3f}, {w * 0.5f, 1.15f, back}},
                {{-0.27f, 0.0f, -back}, {0.27f, 0.5f, back - 0.9f}},
                {{-0.25f, 0.5f, -back}, {0.25f, 1.05f, -back + 0.14f}}};
    case Fitting::Table:
        return {{{-w * 0.5f, 0.0f, -0.4f}, {w * 0.5f, 0.78f, 0.4f}},
                {{-w * 0.5f + 0.05f, 0.0f, -1.01f}, {w * 0.5f - 0.05f, 0.47f, -0.69f}},
                {{-w * 0.5f + 0.05f, 0.0f, 0.69f}, {w * 0.5f - 0.05f, 0.47f, 1.01f}}};
    case Fitting::Reception:
        return {{{-w * 0.5f - 0.03f, 0.0f, -back - 0.05f}, {w * 0.5f + 0.03f, 1.08f, -back + 0.85f}}, {{0.08f, 0.0f, -back + 0.97f}, {0.62f, 1.0f, -back + 1.53f}}};
    case Fitting::Seat:
        return {{{-w * 0.5f, 0.0f, -back}, {w * 0.5f, 0.47f, back}}, {{-w * 0.5f, 0.47f, back - 0.14f}, {w * 0.5f, 0.9f, back}}};
    case Fitting::Bed:
        return {{{-w * 0.5f, 0.0f, -back}, {w * 0.5f, 0.6f, back}}};
    case Fitting::Workbench:
        return {{{-w * 0.5f, 0.0f, -back}, {w * 0.5f, 0.9f, back}}, {{-w * 0.5f, 0.9f, back - 0.05f}, {w * 0.5f, 1.95f, back}}};
    case Fitting::FumeHood:
        return {{{-w * 0.5f, 0.0f, -back}, {w * 0.5f, 0.9f, back}}, {{-w * 0.5f, 0.9f, back - 0.05f}, {w * 0.5f, 1.45f, back}}, {{-w * 0.5f, 1.45f, -back + 0.1f}, {w * 0.5f, size.z, back}}};
    case Fitting::PlantPot:
        return {{{-0.26f, 0.0f, -0.26f}, {0.26f, 0.44f, 0.26f}}};
    default:
        return {{{-w * 0.5f, 0.0f, -back}, {w * 0.5f, size.z, back}}};
    }
}

bool HotDrum(const FacilityLayout& layout, size_t fitting)
{
    const FacilityLayout::Fitted& fitted = layout.fittings[fitting];
    return fitted.kind == Fitting::Drum && layout.flooded < fitted.floor && Mix(layout.seed, static_cast<uint32_t>(fitting) ^ 0x4AD0u) % 100u < 20u;
}

void Furnish(const FacilityLayout& layout, FacilityMap::Blueprint& out, std::vector<WorldObjects::PlacedDoor>& doors)
{
    const std::vector<FacilityMap::WindowSpan> windows = FacilityMap::WindowSpans(layout);
    for (size_t i = 0; i < layout.fittings.size(); ++i)
    {
        const FacilityLayout::Fitted& fitted = layout.fittings[i];
        const glm::vec3 size = FacilityLayout::FittingSize(fitted.kind);
        Maker maker{out};
        // Against a wall, its back a hair off it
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
        // Not stood or hung in front of a window: what hangs, about the height of one, the rest as tall as it is with what is on it or over it
        if (fitted.wall)
        {
            const bool hangs = size.y <= 0.15f;
            const bool over = fitted.kind == Fitting::Basin || fitted.kind == Fitting::Workbench;
            const bool topped = fitted.kind == Fitting::Desk || fitted.kind == Fitting::LabBench || fitted.kind == Fitting::Console || fitted.kind == Fitting::Counter;
            const glm::vec3 lo{-size.x * 0.5f, hangs ? 0.9f : 0.0f, -size.y * 0.5f};
            const glm::vec3 hi{size.x * 0.5f, hangs ? 2.2f : over ? 2.0f : size.z + (topped ? 0.55f : 0.0f), size.y * 0.5f};
            glm::vec3 low{1.0e9f};
            glm::vec3 high{-1.0e9f};
            for (int corner = 0; corner < 8; ++corner)
            {
                const glm::vec3 p = maker.foot + maker.turn * glm::vec3((corner & 1) != 0 ? hi.x : lo.x, (corner & 2) != 0 ? hi.y : lo.y, (corner & 4) != 0 ? hi.z : lo.z);
                low = glm::min(low, p);
                high = glm::max(high, p);
            }
            if (FacilityMap::OverWindow(windows, low, high))
            {
                continue;
            }
        }
        Round round = RoundOf(layout, fitted);
        round.fitting = static_cast<int>(i);
        round.hot = HotDrum(layout, i);
        // In the water standing in a flooded building (FacilityLayout::flooded)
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
                // Each crack wanders out from there in short lengths, finer as it goes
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
        // A cubicle or a shower: its sides and what is in it, its door hung on its front
        if (fitted.kind == Fitting::Toilet || fitted.kind == Fitting::Shower)
        {
            const bool stall = fitted.kind == Fitting::Toilet;
            // Each within its own width, so cubicles side by side meet and do not overlap
            const float back = size.y * 0.5f;
            const float half = size.x * 0.5f;
            constexpr float kSide = 0.025f;
            const float rear = stall ? back : back - 0.04f;
            for (const float s : {-1.0f, 1.0f})
            {
                maker.Solid({s > 0.0f ? half - kSide : -half, 0.0f, -back}, {s > 0.0f ? half : -half + kSide, size.z, rear});
            }
            if (stall)
            {
                maker.Solid({-0.2f, 0.0f, back - 0.72f}, {0.2f, 0.45f, back - 0.22f});
                maker.Solid({-0.2f, 0.0f, back - 0.22f}, {0.2f, 0.85f, back - 0.04f});
                maker.Solid({-half + kSide, 0.0f, back - 0.04f}, {half - kSide, size.z, back});
                for (const float x0 : {-half + kSide, 0.36f})
                {
                    maker.Solid({x0, 0.0f, -back}, {x0 + (half - kSide - 0.36f), size.z, -back + 0.03f});
                }
            }
            else
            {
                maker.Solid({-half, 0.0f, back - 0.04f}, {half, size.z, back});
                maker.Solid({-half + kSide, 0.0f, -back}, {half - kSide, 0.06f, back - 0.04f});
            }
            WorldObjects::PlacedDoor door;
            door.hinge = maker.foot + maker.turn * (stall ? glm::vec3(-0.355f, 0.18f, -back + 0.013f) : glm::vec3(-0.47f, 0.12f, -back + 0.03f));
            door.closedYaw = fitted.yaw;
            // Out of it
            door.openYaw = fitted.yaw + 1.75f;
            door.width = stall ? 0.71f : 0.94f;
            door.height = stall ? 1.77f : 1.9f;
            door.style = stall ? WorldObjects::PlacedDoor::Style::Stall : WorldObjects::PlacedDoor::Style::Shower;
            doors.push_back(door);
        }
        // Felt as what it is made of (Solids), but what hangs on a wall, thin
        else if (hasOwn)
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
