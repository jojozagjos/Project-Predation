#include "Game/World/FacilityCondition.h"

#include "Engine/Render/Sdf.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/mat3x3.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <tuple>
#include <vector>

namespace pred
{
namespace FacilityCondition
{
namespace
{
using Kind = FacilityMap::Piece::Kind;
using Form = FacilityMap::Dressing::Form;
using Cell = FacilityLayout::Cell;
using Condition = FacilityLayout::Condition;
constexpr float kCell = FacilityLayout::kCell;
constexpr float kHalfWall = FacilitySpec::kHalfWall;
constexpr float kClear = FacilityLayout::kClearHeight;

class Random
{
public:
    explicit Random(uint64_t seed) : m_state(seed) {}
    uint32_t Next()
    {
        uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return static_cast<uint32_t>((z ^ (z >> 31)) >> 16);
    }
    float Unit() { return static_cast<float>(Next() & 0xFFFFFFu) / static_cast<float>(1u << 24); }
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    bool Chance(float p) { return Unit() < p; }
    int Int(int low, int high) { return std::min(low + static_cast<int>(Unit() * static_cast<float>(high - low + 1)), high); }

private:
    uint64_t m_state;
};

uint32_t Paint(const glm::vec3& colour)
{
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(colour.r) | (byte(colour.g) << 8) | (byte(colour.b) << 16) | 0xFF000000u;
}

// A wall's face, inside the building, with nothing through it
struct Face
{
    int floor;
    glm::vec3 middle;
    glm::vec3 along;
    glm::vec3 out;
    float clear = kClear;
    glm::ivec2 cell{0};   // the cell it is in
};

// How far along a cell's face anything laid on it may reach either way of its middle
constexpr float kFaceHalf = kCell * 0.5f - kHalfWall - 0.06f;

struct Dresser
{
    const FacilityLayout& layout;
    FacilityMap::Blueprint& out;
    Random random;
    int stains = 0; // laid so far, for the layer each lies in

    void Add(Form form, Kind kind, const glm::vec3& centre, const glm::vec3& size, const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        FacilityMap::Dressing dressing;
        dressing.form = form;
        dressing.kind = kind;
        dressing.centre = centre;
        dressing.size = size;
        dressing.rotation = rotation;
        out.furnishing.push_back(dressing);
    }
    // One of the props modelled for a building (PropKit), its foot at a place
    void Model(const char* name, const glm::vec3& at, float yaw, const glm::vec3& scale = glm::vec3(1.0f))
    {
        Add(Form::Model, Kind::Furniture, at, scale, Yaw(yaw));
        out.furnishing.back().text = name;
    }
    // What was last put down in a colour of its own
    void Dye()
    {
        static constexpr glm::vec3 kDyes[] = {glm::vec3(1.0f), {0.75f, 0.55f, 0.28f}, {1.1f, 0.36f, 0.16f}, {0.42f, 0.36f, 0.22f}, {0.6f, 0.7f, 0.35f}};
        out.furnishing.back().tint = kDyes[random.Int(0, 4)];
    }
    void Solid(const glm::vec3& at, float yaw, const glm::vec3& lo, const glm::vec3& hi)
    {
        FacilityMap::Piece solid;
        solid.kind = Kind::Furniture;
        solid.centre = at + Yaw(yaw) * ((lo + hi) * 0.5f);
        solid.size = hi - lo;
        solid.yaw = yaw;
        out.pieces.push_back(solid);
    }
    glm::quat Yaw(float yaw) const { return glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f)); }
    // Turned to lie on a face
    glm::quat Facing(const glm::vec3& n) const { return Yaw(std::atan2(-n.x, -n.z)); }
    glm::quat Down() const { return glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)); }
    glm::quat Up() const { return glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)); }

    // A stain on a face (FacilityMap::Dressing::Form::Patch)
    void Stain(Kind face, const glm::vec3& at, const glm::quat& lie, float wide, float high, const glm::vec3& tint, float fade, float from = 0.0f)
    {
        FacilityMap::Dressing patch;
        patch.form = Form::Patch;
        patch.kind = face;
        patch.centre = at + lie * glm::vec3(0.0f, 0.0f, -(0.002f + 0.001f * static_cast<float>(stains++ % 4)));
        patch.size = {wide, high, fade};
        patch.rotation = lie;
        patch.tint = tint;
        patch.shape = random.Next();
        patch.from = from;
        out.furnishing.push_back(patch);
    }
    // On a wall's face
    void OnWall(const Face& face, Kind kind, float wide, float bottom, float top, const glm::vec3& tint, float fade, float from = 0.0f)
    {
        wide = std::min(wide, kFaceHalf * 2.0f);
        const float along = random.Range(-(kFaceHalf - wide * 0.5f), kFaceHalf - wide * 0.5f);
        const glm::vec3 at = face.middle + face.along * along + glm::vec3(0.0f, (bottom + top) * 0.5f, 0.0f);
        Stain(kind, at, Facing(face.out), wide, top - bottom, tint, fade, from);
    }

    glm::vec3 Middle(int f, int x, int z) const
    {
        return FacilityMap::ToWorld(layout, f, {static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f});
    }
    // Which space a cell is part of, or none
    int Space(int f, int x, int z) const
    {
        if (x < 0 || z < 0 || x >= layout.width || z >= layout.depth)
        {
            return -9;
        }
        const Cell cell = layout.At(f, x, z);
        return cell == Cell::Room || cell == Cell::Stair ? layout.roomOf[layout.Index(f, x, z)] : cell == Cell::Corridor ? -2 : cell == Cell::Duct ? -3 : -9;
    }

    // Where the floors are clear, every room and corridor cell
    std::vector<std::pair<int, glm::ivec2>> clear;
    std::vector<std::pair<int, glm::ivec2>> open;
    std::vector<Face> faces;

    void Survey()
    {
        std::set<std::tuple<int, int, int>> taken;
        for (const FacilityLayout::Fitted& fitted : layout.fittings)
        {
            taken.insert({fitted.floor, static_cast<int>(std::floor(fitted.at.x)), static_cast<int>(std::floor(fitted.at.y))});
        }
        for (const FacilityLayout::Placed& thing : layout.things)
        {
            taken.insert({thing.floor, static_cast<int>(std::floor(thing.at.x)), static_cast<int>(std::floor(thing.at.y))});
        }
        std::set<std::tuple<int, int, int, int>> holes;
        const auto hole = [&](int f, glm::ivec2 a, glm::ivec2 b)
        {
            const glm::ivec2 low = glm::min(a, b);
            holes.insert({f, low.x, low.y, a.x != b.x ? 0 : 1});
            taken.insert({f, a.x, a.y});
            taken.insert({f, b.x, b.y});
        };
        for (const FacilityLayout::Door& door : layout.doors)
        {
            hole(door.floor, door.cell, door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1)));
        }
        for (const FacilityLayout::Window& window : layout.windows)
        {
            holes.insert({window.floor, window.cell.x, window.cell.y, window.side});
        }
        for (const FacilityLayout::Duct& duct : layout.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                hole(duct.floor, mouth.duct, mouth.open);
            }
        }
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            taken.insert({layout.ground, exit.cell.x, exit.cell.y});
        }
        for (const FacilityLayout::Exit& tunnel : layout.tunnels)
        {
            taken.insert({layout.ground - 1, tunnel.cell.x, tunnel.cell.y});
        }
        const glm::ivec2 kWays[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int f = 0; f < layout.floors; ++f)
        {
            for (int z = 0; z < layout.depth; ++z)
            {
                for (int x = 0; x < layout.width; ++x)
                {
                    const Cell cell = layout.At(f, x, z);
                    if (cell != Cell::Room && cell != Cell::Corridor)
                    {
                        continue;
                    }
                    open.push_back({f, {x, z}});
                    if (taken.count({f, x, z}) == 0)
                    {
                        clear.push_back({f, {x, z}});
                    }
                    const int here = Space(f, x, z);
                    for (const glm::ivec2 way : kWays)
                    {
                        const int there = Space(f, x + way.x, z + way.y);
                        // An inside wall, with no doorway or vent through it
                        if (there == here || there == -9)
                        {
                            continue;
                        }
                        const glm::ivec2 low = glm::min(glm::ivec2(x, z), glm::ivec2(x, z) + way);
                        if (holes.count({f, low.x, low.y, way.x != 0 ? 0 : 1}) != 0)
                        {
                            continue;
                        }
                        const glm::vec3 w{static_cast<float>(way.x), 0.0f, static_cast<float>(way.y)};
                        faces.push_back({f, Middle(f, x, z) + w * (kCell * 0.5f - kHalfWall), glm::vec3(w.z, 0.0f, -w.x), -w, ClearOver(f, {x, z}), {x, z}});
                    }
                }
            }
        }
    }

    // A point on a cell's floor
    glm::vec3 OnFloor(const std::pair<int, glm::ivec2>& cell, float keep = 1.0f)
    {
        keep = std::max(keep, 0.0f);
        return Middle(cell.first, cell.second.x, cell.second.y) + glm::vec3(random.Range(-keep, keep), 0.0f, random.Range(-keep, keep));
    }
    glm::vec3 OnCeiling(const std::pair<int, glm::ivec2>& cell, float keep)
    {
        return OnFloor(cell, keep) + glm::vec3(0.0f, ClearOver(cell.first, cell.second), 0.0f);
    }
    // How high the ceiling is over a cell
    float ClearOver(int f, glm::ivec2 c) const
    {
        const int room = layout.RoomAt(f, c.x, c.y);
        return kClear + (room >= 0 && layout.rooms[static_cast<size_t>(room)].tall ? FacilityLayout::kStorey : 0.0f);
    }

    void Papers(const glm::vec3& at, int count, float spread)
    {
        if (layout.outside.adrift)
        {
            return;
        }
        // Under a flood over the head
        const float lowest = FacilityMap::ToWorld(layout, 0, {0.5f, 0.5f}).y;
        const int storey = static_cast<int>(std::lround((at.y - lowest) / FacilityLayout::kStorey));
        const bool full = layout.flooded >= 0 && storey < layout.flooded;
        const bool under = full || (layout.flooded >= 0 && storey == layout.flooded && layout.floodDepth > 1.2f);
        const float depth = full ? kClear : layout.floodDepth;
        for (int i = 0; i < count; ++i)
        {
            glm::vec3 p = at + glm::vec3(random.Range(-spread, spread), 0.0015f + 0.0008f * static_cast<float>(i % 4), random.Range(-spread, spread));
            glm::quat lie = Yaw(random.Range(0.0f, glm::two_pi<float>()));
            if (under)
            {
                p += glm::vec3(random.Range(-0.6f, 0.6f), random.Range(0.2f, std::min(depth, kClear) - 0.25f), random.Range(-0.6f, 0.6f));
                lie = lie * glm::angleAxis(random.Range(-1.3f, 1.3f), glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(random.Range(-0.6f, 0.6f), glm::vec3(0.0f, 0.0f, 1.0f));
            }
            // Most of them with something on them, the rest face down
            if (random.Chance(0.75f))
            {
                Add(Form::Model, Kind::Furniture, p, glm::vec3(1.0f), lie);
                out.furnishing.back().text = random.Chance(0.5f) ? "paper_a" : "paper_b";
                out.furnishing.back().shape = random.Next() | 0x80000000u;
            }
            else
            {
                Add(Form::Box, Kind::Paper, p, {0.21f, 0.002f, 0.297f}, lie);
            }
        }
    }

    void Scenes()
    {
        using P = FacilityLayout::Purpose;
        // An outpost's halls are kept clear for what is worked on in them
        if (layout.outside.outpost)
        {
            std::erase_if(clear,
                          [&](const auto& cell)
                          {
                              const int room = cell.first == layout.ground ? layout.RoomAt(cell.first, cell.second.x, cell.second.y) : -1;
                              return room >= 0 && (room == layout.entranceRoom || room == layout.service.room ||
                                                   std::any_of(layout.stalls.begin(), layout.stalls.end(), [&](const FacilityLayout::Service& stall) { return stall.there && stall.room == room; }));
                          });
        }
        std::set<std::tuple<int, int, int>> free;
        for (const auto& [f, c] : clear)
        {
            // Nor where water stands
            if (f > layout.flooded)
            {
                free.insert({f, c.x, c.y});
            }
        }
        // The order they are tried in
        std::vector<size_t> order(faces.size());
        for (size_t i = 0; i < order.size(); ++i)
        {
            order[i] = i;
        }
        for (size_t i = order.size(); i > 1; --i)
        {
            std::swap(order[i - 1], order[static_cast<size_t>(random.Int(0, static_cast<int>(i) - 1))]);
        }
        const auto is = [&](const Face& face, std::initializer_list<P> any)
        {
            const int room = layout.RoomAt(face.floor, face.cell.x, face.cell.y);
            return room >= 0 && room != layout.lairRoom && std::find(any.begin(), any.end(), layout.rooms[static_cast<size_t>(room)].purpose) != any.end();
        };
        const auto corridor = [&](const Face& face) { return layout.At(face.floor, face.cell.x, face.cell.y) == Cell::Corridor; };
        const auto against = [&](const auto& wanted) -> const Face*
        {
            for (const size_t i : order)
            {
                const Face& face = faces[i];
                const std::tuple<int, int, int> key{face.floor, face.cell.x, face.cell.y};
                if (free.count(key) != 0 && wanted(face))
                {
                    free.erase(key);
                    return &face;
                }
            }
            return nullptr;
        };
        const auto yawOf = [](const Face& face) { return std::atan2(-face.out.x, -face.out.z); };
        const auto at = [](const Face& face, float along, float from) { return face.middle + face.along * along + face.out * from; };
        const bool hurried = layout.condition == Condition::Hurried;
        const bool burnt = layout.condition == Condition::Burnt;

        if (random.Chance(burnt ? 0.25f : 0.5f))
        {
            // In a room, beside its doorway
            const auto byDoor = [&](const Face& face)
            {
                const glm::ivec2 into{static_cast<int>(std::lround(face.out.x)), static_cast<int>(std::lround(face.out.z))};
                const glm::ivec2 along{static_cast<int>(std::lround(face.along.x)), static_cast<int>(std::lround(face.along.z))};
                return !corridor(face) && std::any_of(layout.doors.begin(), layout.doors.end(), [&](const FacilityLayout::Door& door)
                                                      {
                                                          const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                                                          for (const glm::ivec2 next : {face.cell + along, face.cell - along})
                                                          {
                                                              if (door.floor == face.floor && door.hasDoor && ((door.cell == next && other == next - into) || (other == next && door.cell == next - into)))
                                                              {
                                                                  return true;
                                                              }
                                                          }
                                                          return false;
                                                      });
            };
            if (const Face* face = against(byDoor))
            {
                const glm::vec3 foot = at(*face, 0.0f, 0.62f);
                Model("scene_barricade", foot, yawOf(*face));
                Solid(foot, yawOf(*face), {-0.85f, 0.0f, -0.75f}, {0.75f, 1.2f, 0.55f});
            }
        }
        if (!burnt && random.Chance(hurried ? 0.35f : 0.6f))
        {
            const auto quiet = [&](const Face& face) { return is(face, {P::Store, P::Office, P::Plant, P::Servers, P::Workshop, P::Warehouse, P::PumpRoom}); };
            if (const Face* face = against(quiet))
            {
                Model("scene_bedroll", at(*face, -0.3f, 0.46f), yawOf(*face) + glm::half_pi<float>() + random.Range(-0.06f, 0.06f));
                Model("scene_stove", at(*face, 0.5f, 1.2f), random.Range(0.0f, glm::two_pi<float>()));
                Model("scene_lamp", at(*face, 1.02f, 0.4f), yawOf(*face) + random.Range(-0.3f, 0.3f));
                const int room = layout.RoomAt(face->floor, face->cell.x, face->cell.y);
                const Face* second = random.Chance(0.5f) ? against([&](const Face& other) { return other.floor == face->floor && layout.RoomAt(other.floor, other.cell.x, other.cell.y) == room; }) : nullptr;
                if (second != nullptr)
                {
                    Model("scene_bedroll", at(*second, 0.1f, 0.48f), yawOf(*second) - glm::half_pi<float>() + random.Range(-0.06f, 0.06f));
                    Model("cans", at(*second, 1.15f, 0.9f), random.Range(0.0f, glm::two_pi<float>()));
                }
            }
        }
        if (random.Chance(hurried ? 0.6f : 0.3f))
        {
            const Face* first = against([&](const Face& face) { return is(face, {P::Medbay, P::Lobby, P::Mess}) || corridor(face); });
            const int beds = first != nullptr ? random.Int(1, 3) : 0;
            for (int i = 0; i < beds; ++i)
            {
                const Face* face = i == 0 ? first : against([&](const Face& other)
                                                            { return other.floor == first->floor && glm::distance(other.middle, first->middle) < 7.0f && corridor(other) == corridor(*first); });
                if (face == nullptr)
                {
                    break;
                }
                Model("scene_stretcher", at(*face, 0.0f, 0.44f), yawOf(*face) + glm::half_pi<float>() * (random.Chance(0.5f) ? 1.0f : -1.0f) + random.Range(-0.05f, 0.05f));
                if (i == 0)
                {
                    Model("scene_drip", at(*face, 0.95f, 1.0f), random.Range(0.0f, glm::two_pi<float>()));
                }
                if (i < 2)
                {
                    Model("scene_dressings", at(*face, -0.45f, 1.15f), random.Range(0.0f, glm::two_pi<float>()));
                }
            }
        }
        for (int i = random.Int(burnt ? 0 : 1, 3); i > 0; --i)
        {
            if (const Face* face = against([&](const Face& other) { return is(other, {P::Lab, P::WetLab, P::Medbay}); }))
            {
                Model("scene_spill", at(*face, random.Range(-0.4f, 0.4f), random.Range(0.7f, 1.3f)), random.Range(0.0f, glm::two_pi<float>()));
            }
        }
        if (random.Chance(hurried ? 0.85f : 0.3f) && !layout.outside.adrift)
        {
            if (const Face* face = against([&](const Face& other) { return is(other, {P::Lobby, P::Quarters, P::DiveLocker}); }))
            {
                const glm::vec3 foot = at(*face, random.Range(-0.3f, 0.4f), 0.5f);
                Model("scene_luggage", foot, yawOf(*face));
                Dye();
                Solid(foot, yawOf(*face), {-0.66f, 0.0f, -0.48f}, {0.6f, 0.36f, 0.26f});
            }
        }
        std::erase_if(clear, [&](const auto& cell) { return cell.first > layout.flooded && free.count({cell.first, cell.second.x, cell.second.y}) == 0; });
    }

    void Abandoned()
    {
        // Water come in where it could
        for (const Face& face : faces)
        {
            if (random.Chance(0.14f))
            {
                OnWall(face, Kind::Wall, random.Range(0.5f, 1.3f), random.Range(0.6f, 1.6f), face.clear - 0.01f, {0.62f, 0.55f, 0.42f}, 0.85f, 1.0f);
            }
        }
        for (const auto& cell : open)
        {
            if (random.Chance(0.12f))
            {
                const float wide = random.Range(1.0f, 2.2f);
                Stain(Kind::Ceiling, OnCeiling(cell, 1.4f - wide * 0.5f), Down(), wide, wide * random.Range(0.6f, 1.0f), {0.6f, 0.52f, 0.38f}, 0.85f);
            }
            if (random.Chance(0.08f))
            {
                const float wide = random.Range(0.8f, 1.8f);
                Stain(Kind::Floor, OnFloor(cell, 1.4f - wide * 0.5f), Up(), wide, wide * random.Range(0.6f, 1.0f), {0.62f, 0.6f, 0.56f}, 0.9f);
            }
        }
        for (const auto& cell : clear)
        {
            if (random.Chance(0.07f))
            {
                Papers(OnFloor(cell), random.Int(1, 2), 0.5f);
            }
            // The ceiling's skin come away over a spot, and what fell under it
            if (random.Chance(0.1f) && !layout.outside.adrift)
            {
                const glm::vec3 at = OnFloor(cell, 0.8f);
                Stain(Kind::Ceiling, at + glm::vec3(0.0f, ClearOver(cell.first, cell.second), 0.0f), Down(), random.Range(0.6f, 1.1f), random.Range(0.5f, 0.9f), {0.42f, 0.41f, 0.4f}, 0.3f);
                Model(random.Chance(0.5f) ? "scene_fallen_a" : "scene_fallen_b", at, random.Range(0.0f, glm::two_pi<float>()), glm::vec3(random.Range(0.8f, 1.25f)));
            }
        }
    }

    void Hurried()
    {
        for (const auto& cell : clear)
        {
            if (random.Chance(0.16f))
            {
                Papers(OnFloor(cell), random.Int(1, 4), 0.6f);
            }
            if (random.Chance(0.15f) && !layout.outside.adrift)
            {
                // A bag, dropped
                Model("scene_bag", OnFloor(cell), random.Range(0.0f, glm::two_pi<float>()));
                Dye();
            }
            if (random.Chance(0.08f) && !layout.outside.adrift)
            {
                // A chair knocked over
                Model("chair_fallen", OnFloor(cell, 0.7f), random.Range(0.0f, glm::two_pi<float>()));
            }
        }
    }

    // What its mirrors have been through
    void Mirrors()
    {
        const size_t count = out.furnishing.size();
        for (size_t i = 0; i < count; ++i)
        {
            if (out.furnishing[i].kind != Kind::Mirror || out.furnishing[i].form != Form::Box)
            {
                continue;
            }
            const glm::vec3 centre = out.furnishing[i].centre;
            const glm::vec3 size = out.furnishing[i].size;
            const bool acrossX = size.x >= size.z;
            glm::vec3 n = glm::normalize(out.furnishing[i].rotation * (acrossX ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
            // Out into the cell it hangs in
            for (const auto& [f, cell] : open)
            {
                const glm::vec3 middle = Middle(f, cell.x, cell.y);
                if (std::abs(middle.x - centre.x) < kCell * 0.5f && std::abs(middle.z - centre.z) < kCell * 0.5f && centre.y > middle.y && centre.y < middle.y + kClear)
                {
                    n = glm::dot(middle - centre, n) < 0.0f ? -n : n;
                    break;
                }
            }
            const glm::vec3 at = centre + n * (std::min(size.x, size.z) * 0.5f + 0.001f);
            const float wide = std::max(size.x, size.z);
            const float high = size.y;
            const bool burnt = layout.condition == Condition::Burnt;
            if (layout.condition != Condition::Hurried)
            {
                // Its silver gone from the foot up, or smoked from the top down
                Stain(Kind::Mirror, at, Facing(n), wide, high, burnt ? glm::vec3(0.07f) : glm::vec3(0.4f, 0.36f, 0.28f), 0.8f, burnt ? 1.0f : -1.0f);
                Stain(Kind::Mirror, at, Facing(n), wide, high, burnt ? glm::vec3(0.35f) : glm::vec3(0.62f, 0.6f, 0.54f), 0.9f);
            }
            if (random.Chance(burnt ? 0.6f : layout.condition == Condition::Hurried ? 0.15f : 0.4f))
            {
                Stain(Kind::Mirror, at, Facing(n), wide, high, glm::vec3(0.3f), 0.0f, kCracked);
            }
        }
    }

    void Burnt()
    {
        // Soot: up the walls from where it burnt, thickest under the ceiling
        for (const Face& face : faces)
        {
            if (random.Chance(0.25f))
            {
                OnWall(face, Kind::Wall, random.Range(1.2f, 2.6f), random.Range(0.8f, 1.8f), face.clear - 0.01f, glm::vec3(0.05f), 0.7f, 1.0f);
            }
            if (random.Chance(0.1f))
            {
                // Where it burnt against the wall
                OnWall(face, Kind::Wall, random.Range(0.6f, 1.1f), -0.05f, random.Range(1.5f, 2.6f), glm::vec3(0.07f), 0.55f, -1.0f);
            }
        }
        for (const auto& cell : open)
        {
            if (random.Chance(0.25f))
            {
                const float wide = random.Range(1.6f, 2.6f);
                Stain(Kind::Ceiling, OnCeiling(cell, 1.4f - wide * 0.5f), Down(), wide, wide * random.Range(0.7f, 1.0f), glm::vec3(0.05f), 0.7f);
            }
        }
        for (const auto& cell : clear)
        {
            if (random.Chance(0.18f))
            {
                const float wide = random.Range(0.8f, 1.8f);
                const glm::vec3 at = OnFloor(cell, 1.4f - wide * 0.5f);
                Stain(Kind::Floor, at, Up(), wide, wide * random.Range(0.6f, 1.0f), glm::vec3(0.12f), 0.6f);
                // What burnt there
                Model(random.Chance(0.5f) ? "scene_charred_a" : "scene_charred_b", at, random.Range(0.0f, glm::two_pi<float>()), glm::vec3(random.Range(0.8f, 1.2f)));
            }
        }
    }

    void Frozen()
    {
        // Ice built up in the corner of the floor and the walls
        for (const Face& face : faces)
        {
            if (random.Chance(0.25f))
            {
                const float wide = random.Range(1.2f, kFaceHalf * 2.0f);
                const float along = random.Range(-(kFaceHalf - wide * 0.5f), kFaceHalf - wide * 0.5f);
                Add(Form::Patch, Kind::Frost, face.middle + face.along * along, {wide, random.Range(0.16f, 0.42f), 0.0f}, Facing(face.out));
                out.furnishing.back().shape = random.Next();
            }
            if (random.Chance(0.14f))
            {
                const float from = random.Range(-kFaceHalf + 0.3f, kFaceHalf - 0.9f);
                float along = from;
                for (int i = random.Int(5, 11); i > 0 && along < kFaceHalf - 0.1f; --i)
                {
                    const float length = random.Range(0.06f, 0.2f) + (random.Chance(0.3f) ? random.Range(0.1f, 0.25f) : 0.0f);
                    const float foot = random.Range(0.02f, 0.035f) + length * 0.1f;
                    const glm::vec3 p = face.middle + face.along * along + face.out * (foot * 0.5f + random.Range(0.0f, 0.05f)) + glm::vec3(0.0f, face.clear - length * 0.5f + 0.004f, 0.0f);
                    Add(Form::Cone, Kind::Frost, p, {foot, length, 0.003f}, glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
                    along += random.Range(0.04f, 0.13f);
                }
            }
        }
    }

    // Flooded: a tide line all round the walls where the water stands
    void Flooded()
    {
        for (const Face& face : faces)
        {
            if (face.floor != layout.flooded)
            {
                continue;
            }
            const float line = layout.floodDepth;
            for (int n = random.Int(3, 5); n > 0; --n)
            {
                const float shade = random.Range(0.85f, 1.1f);
                OnWall(face, Kind::Wall, random.Range(0.9f, 2.2f), line - random.Range(0.03f, 0.1f), line + random.Range(0.08f, 0.4f),
                       glm::vec3(0.34f, 0.29f, 0.21f) * shade + glm::vec3(0.06f), random.Range(0.3f, 0.6f));
            }
        }
        // What floats on it, where there is air over it
        if (layout.floodDepth > kClear - 0.05f)
        {
            return;
        }
        for (const auto& cell : clear)
        {
            if (cell.first != layout.flooded || !random.Chance(0.35f))
            {
                continue;
            }
            for (int n = random.Int(1, 4); n > 0; --n)
            {
                const glm::vec3 floor = OnFloor(cell, 1.3f);
                const glm::vec3 at = floor + glm::vec3(0.0f, layout.floodDepth, 0.0f);
                // A little over, a little under, as it lies in it, and tipped a little
                const glm::quat lie = Yaw(random.Range(0.0f, glm::two_pi<float>())) * glm::angleAxis(random.Range(0.03f, 0.08f), glm::vec3(1.0f, 0.0f, 0.0f));
                const float roll = random.Unit();
                if (roll < 0.45f)
                {
                    Add(Form::Box, Kind::Paper, at, {0.21f, 0.004f, 0.297f}, lie); // Sodden, in it
                }
                else if (roll < 0.65f)
                {
                    Add(Form::Box, Kind::Cardboard, at, {random.Range(0.3f, 0.55f), 0.012f, random.Range(0.25f, 0.4f)}, lie);
                }
                else if (roll < 0.8f)
                {
                    Add(Form::Cylinder, Kind::Plastic, at, {0.07f, 0.24f, 0.07f}, lie * glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
                }
                else if (roll < 0.92f)
                {
                    Add(Form::Box, Kind::Wood, at, {random.Range(0.5f, 1.1f), 0.03f, random.Range(0.08f, 0.14f)}, lie);
                }
                else
                {
                    Add(Form::Cylinder, Kind::Plastic, at + glm::vec3(0.0f, 0.02f, 0.0f), {0.09f, 0.1f, 0.09f}, lie);
                }
            }
        }
    }

    // The green of what grows in here, a little apart each time
    glm::vec3 Green() { return glm::vec3(0.34f, 0.52f, 0.24f) * random.Range(0.8f, 1.15f); }

    void Overgrown()
    {
        // Not over the door of a breaker board
        std::vector<glm::vec3> boards;
        for (const FacilityLayout::Placed& thing : layout.things)
        {
            if (thing.thing == FacilityLayout::Thing::Breaker)
            {
                boards.push_back(FacilityMap::PlacedAgainstWall(layout, thing, 0.1f));
            }
        }
        for (const Face& face : faces)
        {
            // Damp up the foot of the wall, green
            if (random.Chance(0.45f))
            {
                OnWall(face, Kind::Wall, random.Range(1.0f, 2.4f), -0.05f, random.Range(0.4f, 1.1f), {0.42f, 0.5f, 0.32f}, 0.8f, -1.0f);
            }
            // Ivy down from the ceiling
            if (random.Chance(0.4f))
            {
                for (int v = random.Int(2, 5); v > 0; --v)
                {
                    glm::vec3 at = face.middle + face.along * random.Range(-kFaceHalf + 0.15f, kFaceHalf - 0.15f) + face.out * 0.018f + glm::vec3(0.0f, face.clear, 0.0f);
                    const float reach = random.Range(0.8f, 2.4f);
                    if (std::any_of(boards.begin(), boards.end(), [&](const glm::vec3& board)
                                    { return at.y > board.y && at.y < board.y + 4.0f && glm::distance(glm::vec2(at.x, at.z), glm::vec2(board.x, board.z)) < 0.62f; }))
                    {
                        continue;
                    }
                    float down = 0.0f;
                    while (down < reach)
                    {
                        const float step = random.Range(0.18f, 0.3f);
                        glm::vec3 to = at + face.along * random.Range(-0.06f, 0.06f) - glm::vec3(0.0f, step, 0.0f);
                        // Kept on its wall's face
                        const float along = glm::dot(to - face.middle, face.along);
                        to += face.along * (std::clamp(along, -kFaceHalf, kFaceHalf) - along);
                        const glm::vec3 run = to - at;
                        Add(Form::Cylinder, Kind::Wood, (at + to) * 0.5f, {0.014f, glm::length(run), 0.014f},
                            glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run)));
                        if (random.Chance(0.7f))
                        {
                            const float size = random.Range(0.16f, 0.26f);
                            Grows(Form::Sprig, to + face.out * (size * 0.35f) - glm::vec3(0.0f, size * 0.3f, 0.0f), glm::vec3(size), Green());
                        }
                        at = to;
                        down += step;
                    }
                }
            }
            // Growing up out of the corner of the floor and the wall
            if (random.Chance(0.25f))
            {
                const glm::vec3 root = face.middle + face.along * random.Range(-kFaceHalf + 0.4f, kFaceHalf - 0.4f) + face.out * 0.22f;
                Grows(Form::Tuft, root, glm::vec3(random.Range(0.35f, 0.6f)), Green());
                if (random.Chance(0.4f))
                {
                    Grows(Form::Shrub, root + face.along * random.Range(-0.3f, 0.3f) + face.out * 0.15f, glm::vec3(random.Range(0.5f, 0.9f)), Green());
                }
            }
        }
        for (const auto& cell : clear)
        {
            if (random.Chance(0.5f))
            {
                // Moss over the floor
                const float wide = random.Range(0.8f, 2.2f);
                Stain(Kind::Floor, OnFloor(cell, 1.4f - wide * 0.5f), Up(), wide, wide * random.Range(0.6f, 1.0f), {0.22f, 0.36f, 0.12f}, 0.6f);
            }
            // Leaves blown in and rotted down where they lay, brown
            if (random.Chance(0.4f))
            {
                const float wide = random.Range(0.5f, 1.2f);
                Stain(Kind::Floor, OnFloor(cell, 1.4f - wide * 0.5f), Up(), wide, wide * random.Range(0.6f, 1.0f), {0.36f, 0.27f, 0.16f}, 0.7f);
            }
            if (random.Chance(0.3f))
            {
                Grows(Form::Tuft, OnFloor(cell, 1.0f), glm::vec3(random.Range(0.25f, 0.45f)), Green());
            }
        }
    }

    // Something growing (Form::Shrub, Tuft, Sprig) at its foot
    void Grows(Form form, const glm::vec3& at, const glm::vec3& size, const glm::vec3& green)
    {
        Add(form, Kind::Leaf, at, size);
        out.furnishing.back().tint = green;
        out.furnishing.back().shape = random.Next();
    }
};

} // namespace

// A stain: its tint on the corners of a grid, a smooth falling away of it
MeshData StainMesh(float wide, float high, const glm::vec3& tint, float fade, uint32_t shape, float from)
{
    const int across = std::clamp(static_cast<int>(wide / 0.045f), 8, 44);
    const int up = std::clamp(static_cast<int>(high / 0.045f), 8, 44);
    const auto hash = [&](int x, int y)
    {
        uint32_t h = shape ^ (static_cast<uint32_t>(x) * 0x8DA6B343u) ^ (static_cast<uint32_t>(y) * 0xD8163841u);
        h ^= h >> 15;
        h *= 0x2C1B3C6Du;
        h ^= h >> 13;
        return static_cast<float>(h & 0xFFFFu) / 65535.0f;
    };
    const auto noise = [&](glm::vec2 p)
    {
        const glm::vec2 i = glm::floor(p);
        glm::vec2 f = p - i;
        f = f * f * (3.0f - 2.0f * f);
        const int x = static_cast<int>(i.x);
        const int y = static_cast<int>(i.y);
        return glm::mix(glm::mix(hash(x, y), hash(x + 1, y), f.x), glm::mix(hash(x, y + 1), hash(x + 1, y + 1), f.x), f.y);
    };
    MeshData mesh;
    for (int j = 0; j <= up; ++j)
    {
        for (int i = 0; i <= across; ++i)
        {
            const glm::vec2 p = glm::vec2(static_cast<float>(i) / static_cast<float>(across), static_cast<float>(j) / static_cast<float>(up)) * 2.0f - 1.0f;
            const glm::vec2 q{p.x * wide * 0.5f, p.y * high * 0.5f};
            const glm::vec2 u{q.x * 0.82f - q.y * 0.57f, q.x * 0.57f + q.y * 0.82f};
            const float broad = noise(u * 2.3f + 40.0f) * 0.65f + noise(u * 4.9f + 25.0f) * 0.35f;
            const float rim = 1.0f - glm::smoothstep(0.6f, 0.98f, std::abs(p.x));
            float strength = 0.0f;
            if (from > 0.0f)
            {
                const float down = 0.5f - p.y * 0.5f;
                const float reach = 0.35f + 0.65f * (noise(glm::vec2(q.x * 2.1f + 12.0f, 3.5f)) * 0.6f + noise(glm::vec2(q.x * 5.3f + 31.0f, 8.5f)) * 0.4f);
                strength = (1.0f - glm::smoothstep(reach * 0.15f, reach, down)) * rim;
            }
            else if (from < 0.0f)
            {
                const float rise = 0.5f + p.y * 0.5f;
                const float half = glm::mix(0.95f, 0.45f, rise);
                strength = (1.0f - glm::smoothstep(half * 0.3f, half, std::abs(p.x) + (broad - 0.5f) * 0.3f)) * (1.0f - glm::smoothstep(0.3f, 0.75f + 0.25f * broad, rise));
            }
            else
            {
                const float in = 1.0f - glm::length(p) + (broad - 0.5f) * 0.6f;
                strength = glm::smoothstep(0.0f, 0.3f + 0.7f * fade, in) * rim * (1.0f - glm::smoothstep(0.6f, 0.98f, std::abs(p.y)));
            }
            strength *= 0.78f + 0.22f * broad;
            mesh.vertices.push_back(MeshVertex{{q.x, q.y, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.5f + q.x, 0.5f + q.y}, Paint(glm::mix(glm::vec3(1.0f), tint, strength))});
        }
    }
    // Facing -z
    for (int j = 0; j < up; ++j)
    {
        for (int i = 0; i < across; ++i)
        {
            const auto a = static_cast<uint32_t>(j * (across + 1) + i);
            const uint32_t b = a + 1;
            const uint32_t c = a + static_cast<uint32_t>(across) + 1;
            const uint32_t d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    return mesh;
}

MeshData CrackMesh(float wide, float high, uint32_t shape)
{
    Random random(shape);
    const glm::vec2 half{wide * 0.5f, high * 0.5f};
    const glm::vec2 struck{random.Range(-0.6f, 0.6f) * half.x, random.Range(-0.5f, 0.6f) * half.y};
    MeshData mesh;
    const auto corner = [&](const glm::vec2& p, float dark)
    { mesh.vertices.push_back(MeshVertex{{p.x, p.y, 0.0f}, {0.0f, 0.0f, -1.0f}, p, Paint(glm::vec3(dark))}); };
    // Seen from -z, whichever way round it is given
    const auto face = [&](std::array<glm::vec2, 3> p, float dark)
    {
        if ((p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[1].y - p[0].y) * (p[2].x - p[0].x) > 0.0f)
        {
            std::swap(p[1], p[2]);
        }
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec2& at : p)
        {
            corner(glm::clamp(at, -half, half), dark);
        }
        mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
    };
    const auto line = [&](const glm::vec2& a, const glm::vec2& b, float thickA, float thickB)
    {
        const glm::vec2 way = b - a;
        const float length = glm::length(way);
        if (length < 1.0e-4f)
        {
            return;
        }
        const glm::vec2 side = glm::vec2(-way.y, way.x) / length;
        face({a - side * thickA, a + side * thickA, b + side * thickB}, 0.3f);
        face({a - side * thickA, b + side * thickB, b - side * thickB}, 0.3f);
    };
    constexpr int kRings = 4;
    const int spokes = random.Int(9, 13);
    std::vector<std::array<glm::vec2, kRings + 2>> points(static_cast<size_t>(spokes));
    for (int i = 0; i < spokes; ++i)
    {
        const float turn = (static_cast<float>(i) + random.Range(-0.32f, 0.32f)) / static_cast<float>(spokes) * glm::two_pi<float>();
        const glm::vec2 way{std::cos(turn), std::sin(turn)};
        const glm::vec2 room{way.x > 0.0f ? (half.x - struck.x) / std::max(way.x, 1.0e-4f) : (half.x + struck.x) / std::max(-way.x, 1.0e-4f),
                             way.y > 0.0f ? (half.y - struck.y) / std::max(way.y, 1.0e-4f) : (half.y + struck.y) / std::max(-way.y, 1.0e-4f)};
        const float reach = std::min(room.x, room.y);
        auto& spoke = points[static_cast<size_t>(i)];
        spoke[0] = struck;
        for (int k = 1; k <= kRings + 1; ++k)
        {
            const float t = std::pow(static_cast<float>(k) / static_cast<float>(kRings + 1), 1.5f);
            const float wander = k == kRings + 1 ? 0.0f : random.Range(-0.05f, 0.05f) * reach;
            spoke[static_cast<size_t>(k)] = struck + way * (reach * t) + glm::vec2(-way.y, way.x) * wander;
        }
        const int runs = random.Chance(0.7f) ? kRings + 1 : random.Int(2, kRings);
        for (int k = 0; k < runs; ++k)
        {
            line(spoke[static_cast<size_t>(k)], spoke[static_cast<size_t>(k) + 1], glm::mix(0.0016f, 0.0006f, static_cast<float>(k) / static_cast<float>(kRings + 1)),
                 glm::mix(0.0016f, 0.0006f, static_cast<float>(k + 1) / static_cast<float>(kRings + 1)));
        }
    }
    for (int i = 0; i < spokes; ++i)
    {
        const auto& a = points[static_cast<size_t>(i)];
        const auto& b = points[static_cast<size_t>((i + 1) % spokes)];
        for (int k = 1; k <= kRings - 1; ++k)
        {
            if (random.Chance(k == 1 ? 0.9f : 0.4f))
            {
                line(a[static_cast<size_t>(k)], b[static_cast<size_t>(k)], 0.0009f, 0.0009f);
            }
        }
        // Gone, down to the board behind it
        if (random.Chance(0.3f))
        {
            const size_t out = static_cast<size_t>(random.Int(1, 2));
            face({struck, a[out], b[out]}, 0.06f);
        }
    }
    return mesh;
}

// Ice built up in the corner of a floor and a wall
MeshData DriftMesh(float wide, float high, uint32_t shape)
{
    const int along = std::clamp(static_cast<int>(wide / 0.05f), 12, 60);
    constexpr int kUp = 12;
    MeshData mesh;
    for (int i = 0; i <= along; ++i)
    {
        const float u = static_cast<float>(i) / static_cast<float>(along) * 2.0f - 1.0f;
        const float x = u * wide * 0.5f;
        const float ends = std::sqrt(std::max(1.0f - u * u, 0.0f));
        const float up = high * ends * (0.45f + 1.1f * Sdf::Fbm(glm::vec3(x * 1.7f, 0.0f, 3.0f), shape, 3));
        const float over = high * 1.25f * ends * (0.45f + 1.1f * Sdf::Fbm(glm::vec3(x * 2.1f, 7.0f, 0.0f), shape, 3));
        for (int j = 0; j <= kUp; ++j)
        {
            const float t = static_cast<float>(j) / static_cast<float>(kUp);
            const float lump = (Sdf::Fbm(glm::vec3(x * 6.0f, t * 3.0f, 1.0f), shape ^ 0x51u, 3) - 0.45f) * 0.5f * high * ends * std::sin(t * glm::pi<float>());
            const float out = over * std::pow(t, 1.6f) + lump - 0.012f * (1.0f - t);
            const float y = up * std::pow(1.0f - t, 1.6f) + lump - 0.012f * t;
            mesh.vertices.push_back(MeshVertex{{x, y, -out}, glm::vec3(0.0f), {x, t * high * 1.6f}, Paint(glm::vec3(1.0f))});
        }
    }
    for (int i = 0; i < along; ++i)
    {
        for (int j = 0; j < kUp; ++j)
        {
            const auto p = static_cast<uint32_t>(i * (kUp + 1) + j);
            const uint32_t q = p + static_cast<uint32_t>(kUp) + 1;
            mesh.indices.insert(mesh.indices.end(), {p, p + 1, q, q, p + 1, q + 1});
        }
    }
    std::vector<glm::vec3> normals(mesh.vertices.size(), glm::vec3(0.0f));
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        const glm::vec3& corner = mesh.vertices[mesh.indices[t]].position;
        const glm::vec3 face = glm::cross(mesh.vertices[mesh.indices[t + 1]].position - corner, mesh.vertices[mesh.indices[t + 2]].position - corner);
        for (size_t k = 0; k < 3; ++k)
        {
            normals[mesh.indices[t + k]] += face;
        }
    }
    // Wound so its faces look out of the corner, whichever way they came out
    const size_t middle = static_cast<size_t>(along / 2) * (kUp + 1) + kUp / 2;
    if (normals[middle].z - normals[middle].y > 0.0f)
    {
        for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
        {
            std::swap(mesh.indices[t + 1], mesh.indices[t + 2]);
        }
        for (glm::vec3& n : normals)
        {
            n = -n;
        }
    }
    for (size_t v = 0; v < mesh.vertices.size(); ++v)
    {
        mesh.vertices[v].normal = glm::length(normals[v]) > 1.0e-9f ? glm::normalize(normals[v]) : glm::normalize(glm::vec3(0.0f, 1.0f, -1.0f));
    }
    return mesh;
}

void Dress(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    if (layout.condition == Condition::Kept && !layout.frozen && !layout.overgrown && layout.flooded < 0)
    {
        return;
    }
    Dresser dresser{layout, out, Random((static_cast<uint64_t>(layout.seed) << 20) ^ 0xC0D171ull)};
    dresser.Survey();
    if (layout.condition != Condition::Kept)
    {
        dresser.Scenes();
    }
    switch (layout.condition)
    {
    case Condition::Abandoned: dresser.Abandoned(); break;
    case Condition::Hurried: dresser.Hurried(); break;
    case Condition::Burnt: dresser.Burnt(); break;
    case Condition::Kept: break;
    }
    if (layout.condition != Condition::Kept)
    {
        dresser.Mirrors();
    }
    if (layout.frozen)
    {
        dresser.Frozen();
    }
    if (layout.overgrown)
    {
        dresser.Overgrown();
    }
    if (layout.flooded >= 0)
    {
        dresser.Flooded();
    }
}

} // namespace FacilityCondition

} // namespace pred
