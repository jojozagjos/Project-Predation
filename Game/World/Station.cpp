#include "Game/World/Station.h"

#include "Engine/Render/Mesh.h"
#include "Game/World/DriftShip.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/PropKit.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <tuple>

namespace pred
{
namespace
{
constexpr float kNode = StationPlan::kHubHalf;
constexpr float kReach = 9.0f;     // and to where the next node's reach begins: all of it on the rooms' three-metre grid
constexpr float kNodeTop = 8.458f;  // where a tower stands on it
constexpr float kLength = 12.0f;   // a stretch of spine
constexpr float kPlateTop = -1.881f;
// What lies under a hub, and the plates under that, so far off the rest that no two of their faces are at one height
constexpr float kHubPlateTop = -2.191f;
constexpr float kSkirtTop = -3.406f;
constexpr float kLevel = 11.3f;    // from one node to the next on top of it
const glm::vec3 kUp{0.0f, 1.0f, 0.0f};

// What a module joined by its -z face fills, about its own middle
struct ModuleShape
{
    StationPlan::Module kind;
    const char* model;
    float half;   // across
    float back;   // to the end of its neck
    float front;
    float top;
    float under;
};
constexpr ModuleShape kHab{StationPlan::Module::Hab, "st_hab", 7.3f, 11.1f, 10.8f, 10.6f, -2.8f};
constexpr ModuleShape kHabLow{StationPlan::Module::HabLow, "st_hab_low", 7.3f, 9.6f, 9.3f, 7.0f, -2.8f};
constexpr ModuleShape kHabTall{StationPlan::Module::HabTall, "st_hab_tall", 7.3f, 8.1f, 7.8f, 17.6f, -2.8f};
constexpr ModuleShape kHabSmall{StationPlan::Module::HabSmall, "st_hab_small", 5.8f, 6.6f, 6.3f, 9.2f, -2.8f};
constexpr ModuleShape kDrum{StationPlan::Module::Drum, "st_drum", 5.6f, 11.1f, 12.4f, 8.0f, -3.2f};

struct TowerKind
{
    const char* model;
    float half;
};
constexpr TowerKind kTowers[] = {{"st_tower_a", 6.0f}, {"st_tower_b", 4.8f}, {"st_tower_c", 3.6f}, {"st_tower_d", 2.8f}};

// Those with no rooms in them
constexpr const char* kPlain[] = {"st_keel", "st_tower", "st_skirt", "st_mast", "st_dish", "st_tanks", "st_bridge", "st_arm", "st_radiator"};

// The faces of a model square to the world, for keeping two pieces' out of one plane
struct Flat
{
    float off = 0.0f;
    glm::vec2 lo{0.0f};
    glm::vec2 hi{0.0f};
    uint32_t look = 0;
};
struct Flats
{
    std::array<std::vector<Flat>, 6> facing; // -x, +x, -y, +y, -z, +z, each in order outwards
    glm::vec3 lo{std::numeric_limits<float>::max()};
    glm::vec3 hi{std::numeric_limits<float>::lowest()};

    void Add(const glm::vec3& out, const glm::vec3& a, const glm::vec3& b, uint32_t look)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::abs(out[axis]) > 0.9999f)
            {
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                facing[static_cast<size_t>(axis * 2 + (out[axis] > 0.0f ? 1 : 0))].push_back({a[axis], {std::min(a[u], b[u]), std::min(a[v], b[v])}, {std::max(a[u], b[u]), std::max(a[v], b[v])}, look});
            }
        }
        lo = glm::min(lo, glm::min(a, b));
        hi = glm::max(hi, glm::max(a, b));
    }
    // Not turned, so still in order
    void Move(const glm::vec3& by)
    {
        for (int way = 0; way < 6; ++way)
        {
            const int axis = way / 2;
            const glm::vec2 across{by[(axis + 1) % 3], by[(axis + 2) % 3]};
            for (Flat& face : facing[static_cast<size_t>(way)])
            {
                face.off += by[axis];
                face.lo += across;
                face.hi += across;
            }
        }
        lo += by;
        hi += by;
    }
    void Sort()
    {
        const auto key = [](const Flat& f) { return std::tie(f.off, f.lo.x, f.lo.y, f.hi.x, f.hi.y, f.look); };
        for (std::vector<Flat>& faces : facing)
        {
            std::sort(faces.begin(), faces.end(), [&](const Flat& a, const Flat& b) { return key(a) < key(b); });
            faces.erase(std::unique(faces.begin(), faces.end(), [&](const Flat& a, const Flat& b) { return key(a) == key(b); }), faces.end());
        }
    }
};

const Flats& FlatsOf(const std::string& model)
{
    static std::mutex lock;
    static std::map<std::string, Flats> made;
    const std::lock_guard<std::mutex> held(lock);
    const auto [found, fresh] = made.try_emplace(model);
    if (fresh)
    {
        for (const PropKit::Part& part : PropKit::Find(model))
        {
            const auto& vertices = part.mesh.vertices;
            const auto& indices = part.mesh.indices;
            for (size_t k = 0; k + 2 < indices.size(); k += 3)
            {
                const glm::vec3& a = vertices[indices[k]].position;
                const glm::vec3& b = vertices[indices[k + 1]].position;
                const glm::vec3& c = vertices[indices[k + 2]].position;
                const glm::vec3 across = glm::cross(b - a, c - a);
                const float area = glm::length(across) * 0.5f;
                if (area > 0.02f)
                {
                    found->second.Add(across / (2.0f * area), glm::min(a, glm::min(b, c)), glm::max(a, glm::max(b, c)), static_cast<uint32_t>(part.kind) * 2654435761u ^ vertices[indices[k]].color);
                }
            }
        }
        found->second.Sort();
    }
    return found->second;
}

Flats Placed(const Flats& own, const StationPlan::Piece& piece)
{
    Flats placed;
    for (int way = 0; way < 6; ++way)
    {
        const int axis = way / 2;
        glm::vec3 out{0.0f};
        out[axis] = way % 2 == 0 ? -1.0f : 1.0f;
        out = piece.turn * out;
        for (const Flat& face : own.facing[static_cast<size_t>(way)])
        {
            glm::vec3 a;
            glm::vec3 b;
            a[axis] = b[axis] = face.off;
            a[(axis + 1) % 3] = face.lo.x;
            a[(axis + 2) % 3] = face.lo.y;
            b[(axis + 1) % 3] = face.hi.x;
            b[(axis + 2) % 3] = face.hi.y;
            placed.Add(out, piece.at + piece.turn * (piece.scale * a), piece.at + piece.turn * (piece.scale * b), face.look);
        }
    }
    for (std::vector<Flat>& faces : placed.facing)
    {
        if (!faces.empty() && faces.front().off > faces.back().off)
        {
            std::reverse(faces.begin(), faces.end());
        }
    }
    return placed;
}

struct Maker
{
    StationPlan plan;
    uint64_t state;

    float Unit()
    {
        state += 0x9E3779B97F4A7C15ull;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return static_cast<float>((z ^ (z >> 31)) >> 40) / 16777216.0f;
    }
    float Range(float a, float b) { return a + (b - a) * Unit(); }
    int Pick(int count) { return std::min(static_cast<int>(Unit() * static_cast<float>(count)), count - 1); }
    bool Chance(float share) { return Unit() < share; }

    static glm::quat Yaw(float degrees) { return glm::angleAxis(glm::radians(degrees), kUp); }

    // A box turned with a piece, square to the world again
    static StationPlan::Room Turned(const glm::vec3& at, const glm::quat& turn, const glm::vec3& lo, const glm::vec3& hi)
    {
        StationPlan::Room room{glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest()), -1};
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 p = at + turn * glm::vec3(corner & 1 ? hi.x : lo.x, corner & 2 ? hi.y : lo.y, corner & 4 ? hi.z : lo.z);
            room.lo = glm::min(room.lo, p);
            room.hi = glm::max(room.hi, p);
        }
        return room;
    }
    bool Free(const StationPlan::Room& want, float give = 0.6f) const
    {
        return std::none_of(plan.filled.begin(), plan.filled.end(),
                            [&](const StationPlan::Room& taken)
                            { return glm::all(glm::lessThan(want.lo + give, taken.hi)) && glm::all(glm::greaterThan(want.hi - give, taken.lo)); });
    }
    void Put(const char* model, const glm::vec3& at, const glm::quat& turn = glm::quat(1.0f, 0.0f, 0.0f, 0.0f), const glm::vec3& scale = glm::vec3(1.0f))
    {
        plan.pieces.push_back({model, at, turn, scale});
    }
    void Fill(StationPlan::Room room)
    {
        room.piece = static_cast<int>(plan.pieces.size()) - 1;
        plan.filled.push_back(room);
    }

    // What has no rooms in it moved by millimetres to where the fewest of its faces lie in one plane with another piece's
    void Unstick()
    {
        constexpr int kSteps = 20; // either way
        constexpr float kStep = 0.004f;
        constexpr float kApart = 0.0043f;
        constexpr float kReachOver = kStep * static_cast<float>(kSteps) + kApart;
        std::vector<Flats> all;
        std::vector<bool> settled;
        for (const StationPlan::Piece& piece : plan.pieces)
        {
            all.push_back(Placed(FlatsOf(piece.model), piece));
            settled.push_back(std::none_of(std::begin(kPlain), std::end(kPlain), [&](const char* model) { return piece.model.starts_with(model); }));
        }
        const std::vector<bool> stays = settled;
        // A second time round with everything in its place
        for (size_t turn = 0; turn < 2 * all.size(); ++turn)
        {
            const size_t p = turn % all.size();
            if (stays[p])
            {
                continue;
            }
            std::array<std::array<float, 2 * kSteps + 1>, 3> met{};
            for (size_t q = 0; q < all.size(); ++q)
            {
                if (q == p || !settled[q] || glm::any(glm::greaterThan(all[p].lo - 0.1f, all[q].hi)) || glm::any(glm::lessThan(all[p].hi + 0.1f, all[q].lo)))
                {
                    continue;
                }
                for (size_t way = 0; way < 6; ++way)
                {
                    const size_t axis = way / 2;
                    const std::vector<Flat>& others = all[q].facing[way];
                    for (const Flat& face : all[p].facing[way])
                    {
                        auto other = std::lower_bound(others.begin(), others.end(), face.off - kReachOver, [](const Flat& a, float off) { return a.off < off; });
                        for (; other != others.end() && other->off < face.off + kReachOver; ++other)
                        {
                            const glm::vec2 shared = glm::min(face.hi, other->hi) - glm::max(face.lo, other->lo);
                            if (face.look == other->look || shared.x <= 0.0f || shared.y <= 0.0f || shared.x * shared.y < 0.02f)
                            {
                                continue;
                            }
                            const float apart = other->off - face.off;
                            const int first = std::max(static_cast<int>(std::ceil((apart - kApart) / kStep)), -kSteps);
                            const int last = std::min(static_cast<int>(std::floor((apart + kApart) / kStep)), kSteps);
                            for (int k = first; k <= last; ++k)
                            {
                                met[axis][static_cast<size_t>(k + kSteps)] += shared.x * shared.y;
                            }
                        }
                    }
                }
            }
            glm::vec3 shift{0.0f};
            for (int axis = 0; axis < 3; ++axis)
            {
                float least = std::numeric_limits<float>::max();
                for (int k = -kSteps; k <= kSteps; ++k)
                {
                    const float cost = met[static_cast<size_t>(axis)][static_cast<size_t>(k + kSteps)] + 1.0e-3f * static_cast<float>(std::abs(k));
                    if (cost < least)
                    {
                        least = cost;
                        shift[axis] = kStep * static_cast<float>(k);
                    }
                }
            }
            plan.pieces[p].at += shift;
            all[p].Move(shift);
            settled[p] = true;
        }
    }

        struct Hub
    {
        glm::vec3 at{0.0f};
        // Which of its ways are used: +z, +x, -z, -x
        std::array<bool, 4> used{};
        bool plated = false;
        int levels = 1; // nodes one on another there
    };
    struct Top
    {
        glm::vec3 at{0.0f};
        float half = 0.0f;
    };
    std::vector<Hub> hubs;
    std::vector<Top> towers;
    struct Stretch
    {
        glm::vec3 at{0.0f};
        float yaw = 0.0f;
        bool open = false; // only a tube in a frame
    };
    std::vector<Stretch> stretches;

    static glm::vec3 Way(int side) { return Yaw(90.0f * static_cast<float>(side)) * glm::vec3(0.0f, 0.0f, 1.0f); }

    int AddHub(const glm::vec3& at)
    {
        plan.hubs.push_back({at, 1, static_cast<int>(plan.pieces.size())});
        Put("st_node", at);
        Put("st_keel_wide", at + kUp * kHubPlateTop, Yaw(Chance(0.5f) ? 90.0f : 0.0f));
        Fill({at + glm::vec3(-8.7f, -2.0f, -8.7f), at + glm::vec3(8.7f, kNodeTop, 8.7f)});
        hubs.push_back({at});
        return static_cast<int>(hubs.size()) - 1;
    }

    // So many stretches of spine out of a hub, to another
    int Run(int from, int side, int stretch)
    {
        const glm::vec3 way = Way(side);
        const bool open = stretch > 1 && Chance(0.45f);
        const int bare = open ? Pick(stretch) : -1;
        // Each drawn out a little, to meet the nodes at both ends
        const float whole = kLength * static_cast<float>(stretch) + 2.0f * (kReach - kNode);
        const float length = whole / static_cast<float>(stretch);
        StationPlan::Link link{from, 0, side, stretch, bare >= 0, {}};
        for (int k = 0; k < stretch; ++k)
        {
            const glm::vec3 at = hubs[static_cast<size_t>(from)].at + way * (kNode + length * (static_cast<float>(k) + 0.5f));
            const float yaw = 90.0f * static_cast<float>(side);
            link.pieces.push_back(static_cast<int>(plan.pieces.size()));
            Put(k == bare ? "st_truss" : Chance(0.6f) ? "st_spine_a" : "st_spine_b", at, Yaw(yaw), {1.0f, 1.0f, length / kLength});
            Fill(Turned(at, Yaw(yaw), {-4.2f, -2.0f, -length * 0.5f}, {4.2f, 5.2f, length * 0.5f}));
            if (k != bare)
            {
                Put("st_keel", at + kUp * kPlateTop, Yaw(yaw));
            }
            stretches.push_back({at, yaw, k == bare});
        }
        const int to = AddHub(hubs[static_cast<size_t>(from)].at + way * (2.0f * kReach + kLength * static_cast<float>(stretch)));
        link.to = to;
        plan.links.push_back(std::move(link));
        hubs[static_cast<size_t>(from)].used[static_cast<size_t>(side)] = true;
        hubs[static_cast<size_t>(to)].used[static_cast<size_t>((side + 2) % 4)] = true;
        return to;
    }

    // Whether there is room for that run and what stands at its end
    bool RoomFor(int from, int side, int stretch) const
    {
        const Hub& hub = hubs[static_cast<size_t>(from)];
        const glm::vec3 way = Way(side);
        const float run = 2.0f * kReach - kNode + kLength * static_cast<float>(stretch);
        const glm::vec3 end = hub.at + way * (run + kNode);
        return !hub.used[static_cast<size_t>(side)] &&
               Free(Turned(hub.at + way * (run + kNode) * 0.5f, Yaw(90.0f * static_cast<float>(side)), {-5.0f, -2.0f, -run * 0.5f + 5.0f}, {5.0f, 6.0f, run * 0.5f - 5.0f})) &&
               Free({end + glm::vec3(-17.0f, -2.0f, -17.0f), end + glm::vec3(17.0f, 20.0f, 17.0f)});
    }

    // Arms of the station out from the hubs there are, each going on a hub or a few
    void Branches(int count, int longest)
    {
        for (int tried = 0; tried < count * 12 && count > 0; ++tried)
        {
            int from = Pick(static_cast<int>(hubs.size()));
            int side = Pick(4);
            const int reach = 1 + Pick(longest);
            int grown = 0;
            for (; grown < reach; ++grown)
            {
                const int stretch = 1 + Pick(3);
                if (!RoomFor(from, side, stretch))
                {
                    break;
                }
                from = Run(from, side, stretch);
            }
            count -= grown > 0 ? 1 : 0;
        }
    }

    // Nodes one on another at a hub, modules on their ways out too
    void Stack(int which, int levels)
    {
        for (int level = 1; level < levels; ++level)
        {
            const glm::vec3 at = hubs[static_cast<size_t>(which)].at + kUp * (kLevel * static_cast<float>(level));
            const StationPlan::Room room{at + glm::vec3(-8.7f, -2.0f, -8.7f), at + glm::vec3(8.7f, kNodeTop, 8.7f)};
            if (!Free(room, 1.0f))
            {
                return;
            }
            Put("st_node", at, Yaw(90.0f * static_cast<float>(Pick(4))));
            // No plant under one over the hangar's way in: it would hang in the hangar
            if (const bool turned = Chance(0.5f); which != plan.front)
            {
                Put("st_keel_wide", at + kUp * kHubPlateTop, Yaw(turned ? 90.0f : 0.0f));
            }
            Fill(room);
            hubs[static_cast<size_t>(which)].levels = level + 1;
            plan.hubs[static_cast<size_t>(which)].levels = level + 1;
            for (int side = 0; side < 4; ++side)
            {
                const ModuleShape* const order[] = {&kHab, &kDrum, &kHabLow, &kHabSmall};
                const int first = Pick(3);
                for (int k = 0; k < 4 && Chance(0.8f); ++k)
                {
                    if (Join(*order[static_cast<size_t>(k == 3 ? 3 : (first + k) % 3)], at + Way(side) * kNode, side))
                    {
                        break;
                    }
                }
            }
        }
    }

    bool Join(const ModuleShape& module, const glm::vec3& face, int side)
    {
        const glm::vec3 at = face + Way(side) * module.back;
        const glm::quat turn = Yaw(90.0f * static_cast<float>(side));
        const StationPlan::Room room = Turned(at, turn, {-module.half, module.under, -module.back + 0.8f}, {module.half, module.top, module.front});
        if (!Free(room))
        {
            return false;
        }
        Put(module.model, at, turn);
        Fill(room);
        if (module.top > 15.0f && Chance(0.7f))
        {
            Put("st_mast_a", at + glm::vec3(Range(-3.0f, 3.0f), module.top - 2.4f, Range(-3.0f, 3.0f)), Yaw(Range(0.0f, 90.0f)), glm::vec3(Range(0.5f, 0.9f)));
        }
        else if (&module != &kDrum && Chance(0.35f))
        {
            Put("st_dish", at + turn * glm::vec3(0.0f, module.top - 2.0f - (&module == &kHabSmall ? 0.6f : 0.0f), module.front - 3.4f), Yaw(Range(0.0f, 360.0f)), glm::vec3(Range(0.7f, 1.0f)));
        }
        return true;
    }

    // Something on each way out of a hub that has nothing yet
    void Dress(int which, float share)
    {
        Hub& hub = hubs[static_cast<size_t>(which)];
        for (int side = 0; side < 4; ++side)
        {
            if (hub.used[static_cast<size_t>(side)] || !Chance(share))
            {
                continue;
            }
            const ModuleShape* const order[] = {&kHab, &kDrum, &kHabTall, &kHabLow, &kHabSmall};
            const int first = Pick(4);
            for (int k = 0; k < 5; ++k)
            {
                const ModuleShape& module = *order[static_cast<size_t>(k == 4 ? 4 : (first + k) % 4)];
                const int piece = static_cast<int>(plan.pieces.size());
                if (Join(module, hub.at + Way(side) * kNode, side))
                {
                    plan.modules.push_back({which, side, module.kind, piece});
                    hub.used[static_cast<size_t>(side)] = true;
                    break;
                }
            }
        }
    }

    void Plate(int which)
    {
        Hub& hub = hubs[static_cast<size_t>(which)];
        const bool wide = Chance(0.6f);
        const bool across = Chance(0.5f);
        const glm::vec3 at = hub.at + glm::vec3(0.0f, kSkirtTop, 0.0f);
        const glm::vec2 half = wide ? glm::vec2(15.0f, 21.0f) : glm::vec2(11.0f, 13.0f);
        const float grown = Range(1.0f, 1.25f);
        const glm::vec2 spread = (across ? glm::vec2(half.y, half.x) : half) * grown + 1.0f;
        if (std::any_of(plates.begin(), plates.end(),
                        [&](const Spread& other) { return std::abs(other.at.x - at.x) < other.half.x + spread.x && std::abs(other.at.z - at.z) < other.half.y + spread.y; }))
        {
            return;
        }
        Put(wide ? "st_skirt_a" : "st_skirt_b", at, Yaw(across ? 90.0f : 0.0f), {grown, 1.0f, grown});
        const glm::vec2 out = (across ? glm::vec2(half.y, half.x) : half) * grown;
        hub.plated = true;
        plates.push_back({at, out});
        // Masts hanging under it
        const int masts = 2 + Pick(3);
        for (int k = 0; k < masts; ++k)
        {
            const glm::vec3 foot = at + glm::vec3(Range(-0.36f, 0.36f) * out.x, -4.1f, Range(-0.36f, 0.36f) * out.y);
            const float size = Range(0.55f, 1.15f);
            Put(Chance(0.4f) ? "st_mast_b" : "st_mast_a", foot, glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)) * Yaw(Range(0.0f, 90.0f)), glm::vec3(size));
        }
    }
    struct Spread
    {
        glm::vec3 at{0.0f};
        glm::vec2 half{0.0f};
    };
    std::vector<Spread> plates;

    void TowerOn(const glm::vec3& foot, int kind, float grown)
    {
        Put(kTowers[kind].model, foot, Yaw(90.0f * static_cast<float>(Pick(4))), {1.0f, grown, 1.0f});
        const float half = kTowers[kind].half;
        Fill({foot + glm::vec3(-half, 0.3f, -half), foot + glm::vec3(half, 30.0f, half)});
        towers.push_back({foot, half});
    }

    // Towers on what is left of the plates
    void TowersOnPlates(int most)
    {
        int made = 0;
        for (int tried = 0; tried < most * 14 && made < most && !plates.empty(); ++tried)
        {
            const Spread& plate = plates[static_cast<size_t>(Pick(static_cast<int>(plates.size())))];
            const int kind = 1 + Pick(3);
            const float half = kTowers[kind].half;
            const glm::vec2 room = plate.half - half - 1.0f;
            if (room.x <= 0.0f || room.y <= 0.0f)
            {
                continue;
            }
            const glm::vec3 foot = plate.at + glm::vec3(Range(-1.0f, 1.0f) * room.x, -0.05f, Range(-1.0f, 1.0f) * room.y);
            if (Free({foot + glm::vec3(-half, 0.3f, -half), foot + glm::vec3(half, 30.0f, half)}, 0.0f))
            {
                TowerOn(foot, kind, Range(0.8f, 1.25f));
                ++made;
            }
        }
    }

    // Thin ways between towers near one another
    void Bridges()
    {
        int made = 0;
        for (size_t a = 0; a < towers.size(); ++a)
        {
            for (size_t b = a + 1; b < towers.size() && made < 14; ++b)
            {
                const glm::vec3 from = towers[a].at;
                const glm::vec3 to = towers[b].at;
                const glm::vec2 apart{to.x - from.x, to.z - from.z};
                const float long_ = glm::length(apart);
                if (long_ < 11.0f || long_ > 46.0f || !Chance(0.75f))
                {
                    continue;
                }
                // Into the lowest step of each
                const float y = std::max(from.y, to.y) + Range(5.0f, 7.5f);
                if (y > std::min(from.y, to.y) + 19.0f)
                {
                    continue;
                }
                // Not over the way into the dock
                bool blocks = false;
                for (int step = 0; step <= 20; ++step)
                {
                    const glm::vec3 p = glm::mix(from, to, static_cast<float>(step) / 20.0f) - plan.dock;
                    blocks = blocks || (p.z > -48.0f && std::abs(p.x) < 22.0f);
                }
                if (blocks)
                {
                    continue;
                }
                Put("st_bridge", {(from.x + to.x) * 0.5f, y, (from.z + to.z) * 0.5f}, glm::angleAxis(std::atan2(apart.x, apart.y), kUp), {1.0f, 1.0f, (long_ - 3.0f) / kLength});
                ++made;
            }
        }
    }

    // Along the spine where there is room: small modules, tanks and radiators
    void AlongSpine(float share)
    {
        for (size_t s = 0; s < stretches.size(); ++s)
        {
            const Stretch stretch = stretches[s];
            const int along = static_cast<int>(std::lround(stretch.yaw / 90.0f));
            for (const int turn : {1, 3})
            {
                const int side = (along + turn) % 4;
                const glm::vec3 way = Way(side);
                if (stretch.open)
                {
                    const glm::vec3 at = stretch.at + way * 3.1f + kUp * 1.25f;
                    const StationPlan::Room room = Turned(at, Yaw(90.0f * static_cast<float>(side)), {-4.3f, -0.7f, 0.3f}, {4.3f, 0.7f, 16.0f});
                    if (Free(room))
                    {
                        Put("st_radiator", at, Yaw(90.0f * static_cast<float>(side)));
                        Fill(room);
                    }
                    continue;
                }
                if (!Chance(share))
                {
                    continue;
                }
                if (Chance(0.5f) && Join(kHabSmall, stretch.at + way * 3.8f, side))
                {
                    continue;
                }
                const glm::vec3 at = stretch.at + way * 7.3f + kUp * 1.3f;
                const StationPlan::Room room = Turned(at, Yaw(stretch.yaw), {-3.5f, -3.5f, -6.0f}, {3.5f, 3.5f, 6.0f});
                if (Free(room))
                {
                    Put("st_tanks", at, Yaw(stretch.yaw));
                    Fill(room);
                }
            }
        }
    }

    // The hangar grown into the rest of it: modules against its sides, plant and towers on its roof, a keel under it
    void BuryBay(const glm::vec3& at)
    {
        constexpr float kSideX = 19.3f;
        constexpr float kRoof = 15.95f;
        for (const int side : {1, 3})
        {
            const glm::vec3 way = Way(side);
            for (const float z : {-14.6f, 0.4f, 14.6f})
            {
                const ModuleShape* const order[] = {&kHab, &kHabLow, &kHabTall};
                const int first = Pick(3);
                for (int k = 0; k < 3; ++k)
                {
                    const ModuleShape& module = *order[static_cast<size_t>((first + k) % 3)];
                    const glm::vec3 foot = at + way * (kSideX + 1.7f) + glm::vec3(0.0f, 0.55f, z);
                    if (z > 10.0f && module.kind == StationPlan::Module::HabTall)
                    {
                        continue;
                    }
                    if (Join(module, foot, side))
                    {
                        break;
                    }
                }
            }
        }
        // Down its roof
        const float turned = Chance(0.5f) ? 1.0f : -1.0f;
        const auto stand = [&](const char* model, const glm::vec3& foot, const glm::quat& turn, const glm::vec3& scale = glm::vec3(1.0f)) { Put(model, at + foot, turn, scale); };
        const auto tower = [&](const glm::vec3& foot, int kind, float grown)
        {
            const float half = kTowers[kind].half;
            const glm::vec3 on = at + foot;
            if (Free({on + glm::vec3(-half, 0.3f, -half), on + glm::vec3(half, 30.0f, half)}))
            {
                TowerOn(on, kind, grown);
            }
        };
        tower({-5.2f * turned, kRoof + 0.3f, -14.0f}, 1, Range(0.85f, 1.1f));
        tower({5.4f * turned, kRoof + 0.3f, -8.0f}, 2, Range(0.8f, 1.05f));
        tower({-6.6f * turned, kRoof + 0.3f, -3.4f}, 3, Range(0.6f, 0.85f));
        stand("st_tanks", {5.6f * turned, kRoof + 3.0f, 4.4f}, Yaw(0.0f), {0.85f, 0.85f, 0.85f});
        stand("st_dish", {-7.4f * turned, kRoof, 6.0f}, Yaw(Range(0.0f, 360.0f)));
        stand("st_mast_a", {9.6f * turned, kRoof - 0.1f, 15.6f}, Yaw(Range(0.0f, 90.0f)), glm::vec3(0.5f));
        stand("st_keel_wide", {0.0f, -2.62f, 0.0f}, Yaw(0.0f), {1.08f, 1.0f, 1.76f});
    }

    // Masts under the hubs
    void Hanging()
    {
        for (const Hub& hub : hubs)
        {
            const int masts = Pick(4);
            for (int k = 0; k < masts && !hub.plated; ++k)
            {
                const glm::vec3 foot = hub.at + glm::vec3(Range(-4.5f, 4.5f), kPlateTop - 4.2f, Range(-4.5f, 4.5f));
                Put(Chance(0.35f) ? "st_mast_b" : "st_mast_a", foot, glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)) * Yaw(Range(0.0f, 90.0f)), glm::vec3(Range(0.45f, 1.0f)));
            }
        }
    }

    // Long arms, out from a plate's edge or a hub's corner
    void Arms(int count)
    {
        for (int k = 0; k < count; ++k)
        {
            const float lean = Range(-14.0f, 14.0f);
            const float grown = Range(1.2f, 2.1f);
            const glm::vec3 scale{1.0f, 1.0f, grown};
            if (!plates.empty())
            {
                const Spread& plate = plates[static_cast<size_t>(Pick(static_cast<int>(plates.size())))];
                const float side = k % 2 == 0 ? 1.0f : -1.0f;
                Put("st_arm", plate.at + glm::vec3(side * (plate.half.x * 0.88f - 2.0f), -2.1f, Range(-0.4f, 0.4f) * plate.half.y), Yaw(side * 90.0f + lean), scale);
            }
            else
            {
                const Hub& hub = hubs[static_cast<size_t>(Pick(static_cast<int>(hubs.size())))];
                const float yaw = 45.0f + 90.0f * static_cast<float>(Pick(4));
                const glm::quat turn = Yaw(yaw);
                const glm::vec3 at = hub.at + turn * glm::vec3(0.0f, 1.8f, 9.2f);
                const StationPlan::Room room = Turned(at, turn, {-2.6f, -2.0f, 3.0f}, {2.6f, 2.0f, 42.0f * grown});
                if (Free(room))
                {
                    Put("st_arm", at, turn, scale);
                    Fill(room);
                }
            }
        }
    }

    void Make(StationPlan::Form form)
    {
        plan.form = form;
        using Form = StationPlan::Form;
        const int first = AddHub({0.0f, 0.0f, 0.0f});
        // The spine, both ways from the first hub
        int front = first;
        int back = first;
        const int hubsAlong = form == Form::Spine ? 11 + Pick(4) : form == Form::Cross ? 8 + Pick(3) : 6 + Pick(3);
        for (int k = 0; k < hubsAlong; ++k)
        {
            const int stretch = form == Form::Works ? 1 + Pick(2) : 1 + Pick(3);
            (k % 2 == 0 ? front : back) = k % 2 == 0 ? Run(front, 0, stretch) : Run(back, 2, stretch);
        }
        if (form == Form::Cross)
        {
            const int out = 3 + Pick(2);
            for (const int side : {1, 3})
            {
                int end = first;
                for (int k = 0; k < out; ++k)
                {
                    end = Run(end, side, 1 + Pick(3));
                }
            }
        }
        // The shuttle's hangar at one end
        size_t way = 0;
        {
            Hub& hub = hubs[static_cast<size_t>(front)];
            const glm::vec3 at = hub.at + glm::vec3(0.0f, 0.0f, kNode + 23.0f);
            plan.front = front;
            plan.dockPiece = static_cast<int>(plan.pieces.size());
            Put("st_bay", at);
            plan.dockRoom = static_cast<int>(plan.filled.size());
            Fill({at + glm::vec3(-20.8f, -3.6f, -22.2f), at + glm::vec3(20.8f, 17.0f, 25.0f)});
            // Nothing across the way in
            way = plan.filled.size();
            Fill({at + glm::vec3(-20.8f, -3.6f, 25.0f), at + glm::vec3(20.8f, 17.0f, 600.0f)});
            hub.used[0] = true;
            plan.dock = at + glm::vec3(0.0f, 0.0f, 22.0f);
        }
        // The other closed
        {
            Hub& hub = hubs[static_cast<size_t>(back)];
            const glm::vec3 at = hub.at - glm::vec3(0.0f, 0.0f, kNode);
            Put("st_cap", at, Yaw(180.0f));
            Fill({at + glm::vec3(-4.2f, -2.0f, -9.2f), at + glm::vec3(4.2f, 5.0f, 0.0f)});
            hub.used[2] = true;
        }
        Branches(form == Form::Spine ? 5 + Pick(3) : form == Form::Cross ? 5 + Pick(3) : 12 + Pick(5), form == Form::Works ? 3 : 2);
        for (size_t k = 0; k < hubs.size(); ++k)
        {
            Dress(static_cast<int>(k), form == Form::Spine ? 0.85f : 0.75f);
        }
        AlongSpine(form == Form::Works ? 0.9f : 0.6f);
        const float plated = form == Form::Works ? 1.0f : form == Form::Cross ? 0.5f : 0.4f;
        for (size_t k = 0; k < hubs.size(); ++k)
        {
            if (Chance(plated) || (k == 0 && form == Form::Works))
            {
                Plate(static_cast<int>(k));
            }
        }
        // The highest over the first hub, lower ones round it
        Stack(first, form == Form::Works ? 4 : 3 + Pick(2));
        for (size_t k = 1; k < hubs.size(); ++k)
        {
            if (Chance(form == Form::Works ? 0.45f : 0.3f))
            {
                Stack(static_cast<int>(k), 2 + Pick(2));
            }
        }
        for (size_t k = 0; k < hubs.size(); ++k)
        {
            const bool main = k == 0;
            if (main || Chance(form == Form::Works ? 0.9f : 0.6f))
            {
                const glm::vec3 foot = hubs[k].at + kUp * (kNodeTop - 0.1f + kLevel * static_cast<float>(hubs[k].levels - 1));
                const float grown = main ? Range(1.0f, 1.35f) : Range(0.75f, 1.1f);
                // The widest there is room for
                for (int kind = main ? 0 : 1 + Pick(3); kind < 4; ++kind)
                {
                    const float half = kTowers[kind].half;
                    if (Free({foot + glm::vec3(-half, 0.3f, -half), foot + glm::vec3(half, 30.0f, half)}, 0.0f))
                    {
                        TowerOn(foot, kind, grown);
                        break;
                    }
                }
            }
        }
        TowersOnPlates(static_cast<int>(plates.size()) * (form == Form::Works ? 4 : 2));
        Bridges();
        Hanging();
        Arms(3 + Pick(4));
        BuryBay(plan.dock - glm::vec3(0.0f, 0.0f, 22.0f));

        plan.lo = glm::vec3(std::numeric_limits<float>::max());
        plan.hi = glm::vec3(std::numeric_limits<float>::lowest());
        plan.filled.erase(plan.filled.begin() + static_cast<std::ptrdiff_t>(way));
        for (const StationPlan::Room& room : plan.filled)
        {
            plan.lo = glm::min(plan.lo, room.lo);
            plan.hi = glm::max(plan.hi, room.hi);
        }
    }
};
} // namespace

const char* StationPlan::FormName(Form form)
{
    switch (form)
    {
    case Form::Spine: return "spine";
    case Form::Cross: return "cross";
    case Form::Works: return "works";
    case Form::Count: break;
    }
    return "";
}

StationPlan StationPlan::Make(uint32_t seed)
{
    return Make(seed, static_cast<Form>((seed * 2654435761u >> 16) % static_cast<uint32_t>(Form::Count)));
}

StationPlan StationPlan::Make(uint32_t seed, Form form)
{
    Maker maker{{}, 0x51A7104Full * (static_cast<uint64_t>(seed) + 1u)};
    maker.Make(form);
    return std::move(maker.plan);
}

void StationPlan::Unstick()
{
    Maker maker{std::move(*this), 0u};
    maker.Unstick();
    *this = std::move(maker.plan);
}

StationPlan StationPlan::Drifting(std::shared_ptr<const AdriftPlan> ship)
{
    StationPlan plan;
    plan.lo = ship->low;
    plan.hi = ship->high;
    plan.ship = std::move(ship);
    return plan;
}

void StationOutside::Build(Scene& scene, MeshLibrary& meshes, const StationPlan& plan, const Transform& where, bool lit)
{
    Clear(scene);
    using Kind = FacilityMap::Piece::Kind;
    for (const StationPlan::Piece& piece : plan.pieces)
    {
        const std::vector<PropKit::Part>& parts = PropKit::Find(piece.model);
        for (size_t k = 0; k < parts.size(); ++k)
        {
            Transform at;
            at.position = where.position + where.rotation * piece.at;
            at.rotation = where.rotation * piece.turn;
            at.scale = piece.scale;
            // A hangar's own are on a supply of their own
            const bool lamp = (parts[k].kind == Kind::LitLetters || parts[k].kind == Kind::Beacon) && piece.model != "st_bay";
            const Kind kind = !lit && lamp ? Kind::Glazing : parts[k].kind;
            if (lamp)
            {
                const AABB bounds = parts[k].mesh.ComputeBounds();
                m_lamps.push_back({m_parts.size(), parts[k].kind, at.position + at.rotation * ((bounds.min + bounds.max) * 0.5f * at.scale)});
            }
            Transform own;
            own.position = piece.at;
            own.rotation = piece.turn;
            own.scale = piece.scale;
            m_own.push_back(own);
            m_pieces.push_back(static_cast<int>(&piece - plan.pieces.data()));
            m_parts.push_back(scene.CreateMeshEntity(piece.model, at, meshes.Upload(parts[k].mesh, piece.model + "_" + std::to_string(k)), FacilityMap::PartMaterial(kind)));
        }
    }
    // A ship's hull, one piece after the last
    const std::vector<HullShell> shells = plan.ship != nullptr ? DriftShells(*plan.ship) : std::vector<HullShell>{};
    const std::string name = plan.ship != nullptr ? "drift_" + std::to_string(plan.ship->kind) + "_" + std::to_string(plan.ship->seed) + "_" : std::string();
    for (size_t k = 0; k < shells.size(); ++k)
    {
        Material material = shells[k].material;
        if (shells[k].lamp)
        {
            m_shellLamps.emplace_back(m_parts.size(), material);
            material.emissive = lit ? material.emissive : glm::vec3(0.0f);
        }
        m_own.emplace_back();
        m_pieces.push_back(static_cast<int>(plan.pieces.size()));
        m_parts.push_back(scene.CreateMeshEntity("drift_hull", where, meshes.Upload(shells[k].mesh, name + std::to_string(k)), material));
    }
    m_lit = lit;
}

void StationOutside::Light(Scene& scene, bool lit)
{
    if (lit == m_lit)
    {
        return;
    }
    m_lit = lit;
    for (const LampOf& lamp : m_lamps)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[lamp.part]))
        {
            renderer->material = FacilityMap::PartMaterial(lit ? lamp.kind : FacilityMap::Piece::Kind::Glazing);
        }
    }
    for (const auto& [part, material] : m_shellLamps)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[part]))
        {
            renderer->material.emissive = lit ? material.emissive : glm::vec3(0.0f);
        }
    }
}

void StationOutside::Glow(Scene& scene, int lamp, float bright)
{
    if (lamp < 0 || lamp >= static_cast<int>(m_lamps.size()))
    {
        return;
    }
    const LampOf& which = m_lamps[static_cast<size_t>(lamp)];
    if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[which.part]))
    {
        renderer->material = FacilityMap::PartMaterial(which.kind);
        renderer->material.emissive *= bright;
    }
}

void StationOutside::Move(Scene& scene, const Transform& where)
{
    for (size_t k = 0; k < m_parts.size(); ++k)
    {
        if (Transform* at = scene.GetTransform(m_parts[k]))
        {
            at->position = where.position + where.rotation * m_own[k].position;
            at->rotation = where.rotation * m_own[k].rotation;
        }
    }
}

void StationOutside::SeenFar(Scene& scene)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->farVisible = true;
        }
    }
}

void StationOutside::SetHeld(Scene& scene, bool held)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->held = held;
        }
    }
}

void StationOutside::Regardless(Scene& scene, bool always)
{
    for (const Entity part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->ignoresHiddenRegions = always;
        }
    }
}

void StationOutside::Clear(Scene& scene)
{
    for (const Entity part : m_parts)
    {
        scene.Destroy(part);
    }
    m_parts.clear();
    m_pieces.clear();
    m_own.clear();
    m_lamps.clear();
    m_shellLamps.clear();
}

void StationOutside::Show(Scene& scene, const std::vector<int>& pieces, bool shown)
{
    for (size_t k = 0; k < m_parts.size(); ++k)
    {
        if (std::find(pieces.begin(), pieces.end(), m_pieces[k]) == pieces.end())
        {
            continue;
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_parts[k]))
        {
            renderer->visible = shown;
        }
    }
}
} // namespace pred
