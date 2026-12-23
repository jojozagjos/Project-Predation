#include "Game/World/SiteTubes.h"

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/LevelLights.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace pred::SiteTubes
{
namespace
{
constexpr float kOut = kRadius + kShell;
// Up to a building's outside, from the middle of its wall
constexpr float kInto = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
constexpr float kPortHalf = 0.6f;
// Round it, in degrees from level: its inside goes from one edge of its floor over to the other, a port two of the steps on each side
constexpr std::array<float, 24> kRound = {-47.2f, -30.0f, -12.5f, 5.0f,   17.0f,  29.0f,  41.0f,  56.0f,  73.0f,  90.0f,  107.0f, 124.0f,
                                          139.0f, 151.0f, 163.0f, 175.0f, 192.5f, 210.0f, 227.2f, 240.0f, 255.0f, 270.0f, 285.0f, 299.0f};
constexpr int kFloorEdge = 18;
constexpr int kPortLow = 3;
constexpr int kPortHigh = 6;
constexpr int kFarPortLow = 12;
constexpr int kFarPortHigh = 15;

float Round(int k)
{
    const int all = static_cast<int>(kRound.size());
    return glm::radians(kRound[static_cast<size_t>(k % all)] + 360.0f * static_cast<float>(k / all));
}

// A place on its way
struct Station
{
    glm::vec3 at{0.0f};
    glm::vec3 along{0.0f, 0.0f, 1.0f};
    bool port = false; // from here to the next, a port either side
    bool turning = false;
    bool sleeve = false; // in the wall of a building
};

struct Surface
{
    MeshData mesh;

    void Quad(const std::array<glm::vec3, 4>& p, const std::array<glm::vec3, 4>& n)
    {
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (size_t k = 0; k < 4; ++k)
        {
            MeshVertex vertex;
            vertex.position = p[k];
            vertex.normal = n[k];
            vertex.uv = {k == 1 || k == 2 ? 1.0f : 0.0f, k >= 2 ? 1.0f : 0.0f};
            mesh.vertices.push_back(vertex);
        }
        const bool turned = glm::dot(glm::cross(p[1] - p[0], p[2] - p[0]), n[0] + n[1] + n[2] + n[3]) < 0.0f;
        for (const uint32_t k : turned ? std::array<uint32_t, 6>{0, 2, 1, 0, 3, 2} : std::array<uint32_t, 6>{0, 1, 2, 0, 2, 3})
        {
            mesh.indices.push_back(first + k);
        }
    }

    void Flat(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, const glm::vec3& facing) { Quad({a, b, c, d}, {facing, facing, facing, facing}); }
};

glm::vec3 Across(const Station& s)
{
    return {-s.along.z, 0.0f, s.along.x};
}

glm::vec3 Outward(const Station& s, float angle)
{
    return Across(s) * std::cos(angle) + glm::vec3(0.0f, std::sin(angle), 0.0f);
}

glm::vec3 On(const Station& s, float angle, float radius)
{
    return s.at + glm::vec3(0.0f, kMiddle, 0.0f) + Outward(s, angle) * radius;
}

bool InPort(int k)
{
    return (k >= kPortLow && k < kPortHigh) || (k >= kFarPortLow && k < kFarPortHigh);
}

void Open(const Into& into, const SitePlan::Tube& way, uint32_t seed)
{
    const Material paving = Surfaces::ApplyWorn(Material::Diffuse({0.42f, 0.42f, 0.41f}, 0.85f), "concrete_slab", 3.0f, 0.3f);
    Material steel = Material::Diffuse({0.19f, 0.205f, 0.215f}, 0.5f);
    steel.metallic = 0.4f;
    const Material sheet = Surfaces::ApplyWorn(Material::Diffuse({0.4f, 0.42f, 0.43f}, 0.55f), "shed_roof", 2.0f, 0.3f);
    Material lens = Material::Diffuse({0.85f, 0.85f, 0.8f}, 0.4f);
    lens.weathering = 0.0f;

    MapBuilder& builder = into.builder;
    constexpr float kPost = kOpenHalf - 0.02f;
    constexpr float kEave = kOpenHalf + 0.28f;
    constexpr float kThick = 0.09f;  // the posts
    constexpr float kBeam = 0.15f;
    constexpr float kSheet = 0.035f;
    constexpr float kEvery = 3.4f;
    const float floor = way.points.front().y;
    const auto box = [&](const char* name, const glm::vec3& at, float yaw, const glm::vec3& size, const Material& material, bool solid)
    {
        Transform where;
        where.position = at;
        where.rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        if (solid)
        {
            builder.AddBox(name, where, size, material);
        }
        else
        {
            builder.AddMesh(name, where, Primitives::Box(size), material, false);
        }
    };
    int lamps = 0;
    const size_t runs = way.points.size() - 1;
    for (size_t w = 0; w < runs; ++w)
    {
        const glm::vec3 a = way.points[w];
        const glm::vec3 b = way.points[w + 1];
        const glm::vec3 along = glm::normalize(glm::vec3(b.x - a.x, 0.0f, b.z - a.z));
        const glm::vec3 side{-along.z, 0.0f, along.x};
        const float yaw = std::atan2(along.x, along.z);
        const float length = glm::distance(glm::vec2(a.x, a.z), glm::vec2(b.x, b.z));
        const auto at = [&](float s, float across, float up) { return glm::vec3(a.x, floor + up, a.z) + along * s + side * across; };
        // Up to the wall at an end, up to the corner's own piece at a turn
        const float first = w == 0 ? kInto : kOpenHalf;
        const float last = length - (w + 1 == runs ? kInto : kOpenHalf);
        box("site_way_path", at((first + last) * 0.5f, 0.0f, -0.09f), yaw, {kOpenHalf * 2.0f, 0.26f, last - first}, paving, true);
        const float roofFrom = w == 0 ? kInto : kEave - 0.06f;
        const float roofTo = length - (w + 1 == runs ? kInto : kEave - 0.06f);
        box("site_way_roof", at((roofFrom + roofTo) * 0.5f, 0.0f, kOpenUnder + kBeam + 0.06f + kSheet * 0.5f), yaw, {kEave * 2.0f, kSheet, roofTo - roofFrom}, sheet, true);
        const float postFrom = w == 0 ? kInto + 0.35f : kPost;
        const float postTo = length - (w + 1 == runs ? kInto + 0.35f : kPost);
        for (const float s : {-1.0f, 1.0f})
        {
            // Beams along its posts, and a gutter along one edge
            box("site_way_beam", at((postFrom + postTo) * 0.5f, s * kPost, kOpenUnder + kBeam * 0.5f), yaw, {kThick - 0.01f, kBeam, postTo - postFrom + kThick}, steel, false);
        }
        box("site_way_gutter", at((roofFrom + roofTo) * 0.5f, kEave + 0.045f, kOpenUnder + kBeam + 0.03f), yaw, {0.09f, 0.1f, roofTo - roofFrom}, steel, false);
        const int bays = std::max(1, static_cast<int>(std::round((postTo - postFrom) / kEvery)));
        for (int i = 0; i <= bays; ++i)
        {
            const float s = postFrom + (postTo - postFrom) * static_cast<float>(i) / static_cast<float>(bays);
            // The corner's posts stand with the run before it
            const bool shared = w > 0 && i == 0;
            for (const float across : {-kPost, kPost})
            {
                if (!shared)
                {
                    box("site_way_post", at(s, across, kOpenUnder * 0.5f), yaw, {kThick, kOpenUnder, kThick}, steel, true);
                    box("site_way_foot", at(s, across, 0.05f), yaw, {0.2f, 0.024f, 0.2f}, steel, false);
                }
            }
            box("site_way_rafter", at(s, 0.0f, kOpenUnder + kBeam + 0.02f), yaw, {kEave * 2.0f - 0.06f, 0.075f, 0.07f}, steel, false);
            if (i < bays && i % 2 == 0)
            {
                const float mid = s + (postTo - postFrom) / static_cast<float>(bays) * 0.5f;
                box("site_way_lamp_rail", at(mid, 0.0f, kOpenUnder + kBeam + 0.02f), yaw, {kPost * 2.0f, 0.05f, 0.09f}, steel, false);
                const glm::vec3 lamp = at(mid, 0.0f, kOpenUnder + 0.1f);
                box("site_way_lamp", lamp, yaw, {0.16f, 0.07f, 0.9f}, lens, false);
                if (into.lights != nullptr)
                {
                    into.lights->Add(into.scene, into.meshes, LightKind::Area, LightMood::Steady, lamp - glm::vec3(0.0f, 0.12f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 0,
                                     (seed * 2654435761u ^ (0xC0BE0000u + static_cast<uint32_t>(lamps++))) | 1u, 7.0f);
                }
            }
        }
        // Its end's gutter runs down the last post
        if (w == 0)
        {
            box("site_way_pipe", at(postFrom, kEave + 0.045f, (kOpenUnder + kBeam) * 0.5f), yaw, {0.07f, kOpenUnder + kBeam, 0.07f}, steel, false);
        }
        if (w + 1 < runs)
        {
            const glm::vec3 corner{b.x, floor, b.z};
            box("site_way_path", corner + glm::vec3(0.0f, -0.09f, 0.0f), yaw, {kOpenHalf * 2.0f, 0.26f, kOpenHalf * 2.0f}, paving, true);
            box("site_way_roof", corner + glm::vec3(0.0f, kOpenUnder + kBeam + 0.06f + kSheet * 1.5f + 0.002f, 0.0f), yaw, {kEave * 2.0f + 0.2f, kSheet, kEave * 2.0f + 0.2f}, sheet, true);
            // The two posts on the far side of the turn
            for (const float across : {-kPost, kPost})
            {
                box("site_way_post", at(length + kPost, across, kOpenUnder * 0.5f), yaw, {kThick, kOpenUnder, kThick}, steel, true);
                box("site_way_foot", at(length + kPost, across, 0.05f), yaw, {0.2f, 0.024f, 0.2f}, steel, false);
            }
            for (const float s : {-1.0f, 1.0f})
            {
                box("site_way_beam", at(length + s * kPost, 0.0f, kOpenUnder + kBeam * 0.5f), yaw, {kPost * 2.0f - kThick, kBeam - 0.01f, kThick - 0.02f}, steel, false);
                box("site_way_beam", at(length, s * kPost, kOpenUnder + kBeam * 0.5f), yaw, {kThick - 0.02f, kBeam - 0.01f, kPost * 2.0f - kThick}, steel, false);
            }
        }
    }
}
} // namespace

void Build(const Into& into, const std::vector<SitePlan::Tube>& tubes, uint32_t seed, const std::function<float(float, float)>& ground,
           std::vector<std::pair<glm::vec3, glm::vec3>>& insides)
{
    Material skin = Material::Diffuse({0.72f, 0.73f, 0.71f}, 0.6f);
    Material lining = Material::Diffuse({0.66f, 0.68f, 0.68f}, 0.5f);
    lining.weathering = 0.0f;
    Material hoop = Material::Diffuse({0.2f, 0.215f, 0.22f}, 0.45f);
    hoop.metallic = 0.4f;
    hoop.weathering = 0.3f;
    Material rubber = Material::Diffuse({0.045f, 0.045f, 0.048f}, 0.75f);
    rubber.weathering = 0.0f;
    Material grating = Surfaces::ApplyWorn(Material::Diffuse({0.3f, 0.31f, 0.32f}, 0.55f), "deck_plate", 2.0f, 0.4f);
    grating.weathering = 0.0f;
    Material pane = Material::Diffuse({0.6f, 0.68f, 0.7f}, 0.05f);
    pane.glass = 0.82f;
    pane.weathering = 0.0f;

    MapBuilder& builder = into.builder;
    const auto place = [&](const char* name, const glm::vec3& at, MeshData mesh, const Material& material, bool solid)
    {
        if (mesh.indices.empty())
        {
            return;
        }
        for (MeshVertex& vertex : mesh.vertices)
        {
            vertex.position -= at;
        }
        builder.AddMesh(name, Transform{at}, mesh, material, solid);
    };

    for (size_t t = 0; t < tubes.size(); ++t)
    {
        if (tubes[t].points.size() < 2)
        {
            continue;
        }
        builder.SetStructure(into.physics.NewOverlapGroup());
        if (tubes[t].open)
        {
            Open(into, tubes[t], seed + static_cast<uint32_t>(t));
            continue;
        }
        std::vector<glm::vec3> line = tubes[t].points;
        for (glm::vec3& p : line)
        {
            p.y = line.front().y;
        }
        const size_t runs = line.size() - 1;
        std::vector<Station> stations;
        std::vector<Station> hoops;
        std::vector<Station> feet;
        int lamps = 0;
        // A lamp in its top there, lighting no further than from `lo` to `hi`
        const auto hang = [&](const Station& s, const glm::vec3& lo, const glm::vec3& hi)
        {
            const glm::vec3 lamp = On(s, glm::half_pi<float>(), kRadius - 0.12f);
            Transform mount;
            mount.position = lamp + glm::vec3(0.0f, 0.07f, 0.0f);
            mount.rotation = glm::angleAxis(std::atan2(s.along.x, s.along.z), glm::vec3(0.0f, 1.0f, 0.0f));
            builder.AddMesh("site_tube_lamp", mount, Primitives::Box({0.34f, 0.08f, 0.34f}), hoop, false);
            if (into.lights != nullptr)
            {
                const int made = into.lights->Add(into.scene, into.meshes, LightKind::Ceiling, LightMood::Steady, lamp, glm::vec3(0.0f, -1.0f, 0.0f), 0,
                                                  (seed * 2654435761u ^ static_cast<uint32_t>(t * 4096u + static_cast<uint32_t>(lamps++))) | 1u, 5.5f);
                const glm::vec3 reach{kOut, 0.0f, kOut};
                into.lights->Bound(made, lo - reach - glm::vec3(0.0f, 0.5f, 0.0f), hi + reach + glm::vec3(0.0f, kTop, 0.0f));
            }
        };
        for (size_t w = 0; w < runs; ++w)
        {
            const glm::vec3 way = glm::normalize(line[w + 1] - line[w]);
            const glm::vec3 from = w == 0 ? line[w] : line[w] + way * kBend;
            const glm::vec3 to = w + 1 == runs ? line[w + 1] : line[w + 1] - way * kBend;
            const float length = glm::dot(to - from, way);
            const auto put = [&](float s) { return Station{from + way * s, way}; };
            const float first = w == 0 ? kInto : 0.0f;
            const float last = w + 1 == runs ? length - kInto : length;
            if (w == 0)
            {
                stations.push_back(put(0.0f));
                stations.back().sleeve = true;
                hoops.push_back(put(first + 0.1f));
            }
            // Its ports, evenly along it
            const int ports = last - first < 3.0f ? 0 : static_cast<int>((last - first) / 4.5f + 0.5f);
            const auto portAt = [&](int k) { return first + (last - first) * (static_cast<float>(k) + 0.5f) / static_cast<float>(std::max(ports, 1)); };
            float done = first;
            const auto upTo = [&](float s)
            {
                // No piece longer than this
                const int pieces = std::max(static_cast<int>(std::ceil((s - done) / 2.5f)), 1);
                for (int k = 0; k < pieces; ++k)
                {
                    stations.push_back(put(glm::mix(done, s, static_cast<float>(k) / static_cast<float>(pieces))));
                }
                done = s;
            };
            for (int k = 0; k < ports; ++k)
            {
                upTo(portAt(k) - kPortHalf);
                stations.push_back(put(done));
                stations.back().port = true;
                done += kPortHalf * 2.0f;
            }
            if (last > done + 0.01f)
            {
                upTo(last);
            }
            // Its hoops, clear of the ports
            const int hooped = std::max(static_cast<int>((last - first) / 1.5f), 1);
            for (int k = 0; k <= hooped; ++k)
            {
                const float s = first + 0.1f + (last - first - 0.2f) * static_cast<float>(k) / static_cast<float>(hooped);
                bool clear = (k > 0 || w > 0) && (k < hooped || w + 1 < runs);
                for (int p = 0; p < ports; ++p)
                {
                    clear = clear && std::abs(s - portAt(p)) > kPortHalf + 0.22f;
                }
                if (clear)
                {
                    hoops.push_back(put(s));
                }
            }
            for (float s = first + 1.2f; s < last - 0.4f; s += 4.0f)
            {
                feet.push_back(put(s));
            }
            if (w + 1 == runs)
            {
                hoops.push_back(put(last - 0.1f));
                stations.push_back(put(last));
                stations.back().sleeve = true;
                stations.push_back(put(length));
            }
            else
            {
                // Round the elbow
                const glm::vec3 next = glm::normalize(line[w + 2] - line[w + 1]);
                const glm::vec3 middle = line[w + 1] - way * kBend + next * kBend;
                constexpr int kSteps = 7;
                for (int k = 0; k < kSteps; ++k)
                {
                    const float a = glm::half_pi<float>() * static_cast<float>(k) / kSteps;
                    Station s;
                    s.at = middle - next * (kBend * std::cos(a)) + way * (kBend * std::sin(a));
                    s.along = glm::normalize(way * std::cos(a) + next * std::sin(a));
                    s.turning = true;
                    stations.push_back(s);
                    hoops.push_back(s);
                }
                const glm::vec3 slant = glm::normalize(way + next);
                hang({middle + glm::normalize(way - next) * kBend, slant}, line[w + 1] - glm::vec3(kBend, 0.0f, kBend), line[w + 1] + glm::vec3(kBend, 0.0f, kBend));
            }
            // What is inside the straight of it
            const glm::vec3 wide{kRadius - 0.15f, 0.0f, kRadius - 0.15f};
            insides.emplace_back(glm::min(from, to) - wide - glm::vec3(0.0f, 0.05f, 0.0f), glm::max(from, to) + wide + glm::vec3(0.0f, kMiddle + kRadius, 0.0f));
            // Lit from along its top
            const int lit = std::max(static_cast<int>(length / 7.0f + 0.5f), length > 2.5f ? 1 : 0);
            for (int k = 0; k < lit; ++k)
            {
                hang(put(length * (static_cast<float>(k) + 0.5f) / static_cast<float>(lit)), glm::min(from, to), glm::max(from, to));
            }
        }

        // The shell, inside and out, its floor and its ports, in lengths short enough to be drawn only where they are
        const int all = static_cast<int>(kRound.size());
        size_t i = 0;
        while (i + 1 < stations.size())
        {
            Surface inside, outside, floor, frames, panes, pipes;
            const Station start = stations[i];
            const bool sleeve = start.sleeve;
            float run = 0.0f;
            for (; i + 1 < stations.size() && run < 6.0f && stations[i].sleeve == sleeve; ++i)
            {
                const Station& a = stations[i];
                const Station& b = stations[i + 1];
                run += glm::distance(a.at, b.at);
                for (int k = 0; k < all; ++k)
                {
                    if (a.port && InPort(k))
                    {
                        continue;
                    }
                    const float u = Round(k);
                    const float v = Round(k + 1);
                    outside.Quad({On(a, u, kOut), On(b, u, kOut), On(b, v, kOut), On(a, v, kOut)}, {Outward(a, u), Outward(b, u), Outward(b, v), Outward(a, v)});
                    if (k < kFloorEdge)
                    {
                        inside.Quad({On(a, u, kRadius), On(b, u, kRadius), On(b, v, kRadius), On(a, v, kRadius)}, {-Outward(a, u), -Outward(b, u), -Outward(b, v), -Outward(a, v)});
                    }
                }
                floor.Flat(On(a, Round(0), kRadius), On(b, Round(0), kRadius), On(b, Round(kFloorEdge), kRadius), On(a, Round(kFloorEdge), kRadius), {0.0f, 1.0f, 0.0f});
                // Two conduits along up one side of its top
                for (const float angle : {glm::radians(62.0f), glm::radians(66.5f)})
                {
                    constexpr int kSides = 6;
                    for (int k = 0; k < kSides; ++k)
                    {
                        const auto ring = [&](const Station& s, int n)
                        {
                            const float round = glm::two_pi<float>() * static_cast<float>(n) / kSides;
                            const glm::vec3 up = -Outward(s, angle);
                            const glm::vec3 side = glm::cross(s.along, up);
                            const glm::vec3 way = up * std::cos(round) + side * std::sin(round);
                            return std::pair{On(s, angle, kRadius - 0.045f) + way * 0.032f, way};
                        };
                        const auto [p0, n0] = ring(a, k);
                        const auto [p1, n1] = ring(b, k);
                        const auto [p2, n2] = ring(b, k + 1);
                        const auto [p3, n3] = ring(a, k + 1);
                        pipes.Quad({p0, p1, p2, p3}, {n0, n1, n2, n3});
                    }
                }
                for (const bool far : {false, true})
                {
                    if (!a.port)
                    {
                        break;
                    }
                    const int low = far ? kFarPortLow : kPortLow;
                    const int high = far ? kFarPortHigh : kPortHigh;
                    for (int k = low; k < high; ++k)
                    {
                        const float u = Round(k);
                        const float v = Round(k + 1);
                        const float outer = kRadius + 0.075f;
                        const float inner = kRadius + 0.055f;
                        panes.Quad({On(a, u, outer), On(b, u, outer), On(b, v, outer), On(a, v, outer)}, {Outward(a, u), Outward(b, u), Outward(b, v), Outward(a, v)});
                        panes.Quad({On(a, u, inner), On(b, u, inner), On(b, v, inner), On(a, v, inner)}, {-Outward(a, u), -Outward(b, u), -Outward(b, v), -Outward(a, v)});
                    }
                    // Round it, a frame through the shell and proud of it both sides
                    std::vector<std::pair<float, float>> loop; // round, along
                    for (int k = low; k <= high; ++k)
                    {
                        loop.emplace_back(Round(k), 0.0f);
                    }
                    for (int k = high; k >= low; --k)
                    {
                        loop.emplace_back(Round(k), glm::distance(a.at, b.at));
                    }
                    const float midRound = (Round(low) + Round(high)) * 0.5f;
                    const float midAlong = glm::distance(a.at, b.at) * 0.5f;
                    constexpr float kWide = 0.075f;
                    const auto grown = [&](const std::pair<float, float>& p)
                    { return std::pair{p.first + (p.first > midRound ? 1.0f : -1.0f) * (std::abs(p.first - Round(low)) < 1e-4f || std::abs(p.first - Round(high)) < 1e-4f ? kWide / kOut : 0.0f),
                                       p.second + (p.second > midAlong ? kWide : -kWide)}; };
                    const auto at = [&](const std::pair<float, float>& p, float radius) { return On(a, p.first, radius) + a.along * p.second; };
                    for (size_t k = 0; k < loop.size(); ++k)
                    {
                        const auto p = loop[k];
                        const auto q = loop[(k + 1) % loop.size()];
                        const auto pp = grown(p);
                        const auto qq = grown(q);
                        const glm::vec3 up = Outward(a, p.first);
                        const glm::vec3 upQ = Outward(a, q.first);
                        const glm::vec3 centre = On(a, midRound, kOut) + a.along * midAlong;
                        constexpr float kProudOut = kOut + 0.035f;
                        constexpr float kProudIn = kRadius - 0.025f;
                        frames.Quad({at(p, kProudOut), at(q, kProudOut), at(qq, kProudOut), at(pp, kProudOut)}, {up, upQ, upQ, up});
                        frames.Quad({at(p, kProudIn), at(q, kProudIn), at(qq, kProudIn), at(pp, kProudIn)}, {-up, -upQ, -upQ, -up});
                        const glm::vec3 edge = glm::normalize(at(q, kOut) - at(p, kOut));
                        glm::vec3 inwards = glm::normalize(glm::cross(edge, glm::normalize(up + upQ)));
                        inwards = glm::dot(inwards, centre - at(p, kOut)) < 0.0f ? -inwards : inwards;
                        frames.Flat(at(p, kProudIn), at(q, kProudIn), at(q, kProudOut), at(p, kProudOut), inwards);
                        frames.Flat(at(pp, kOut - 0.02f), at(qq, kOut - 0.02f), at(qq, kProudOut), at(pp, kProudOut), -inwards);
                        frames.Flat(at(pp, kProudIn), at(qq, kProudIn), at(qq, kRadius + 0.02f), at(pp, kRadius + 0.02f), -inwards);
                    }
                }
            }
            const glm::vec3 at = start.at;
            place("site_tube", at, std::move(inside.mesh), lining, !sleeve);
            place("site_tube", at, std::move(outside.mesh), skin, !sleeve);
            place("site_tube_floor", at, std::move(floor.mesh), grating, !sleeve);
            place("site_tube_conduit", at, std::move(pipes.mesh), hoop, false);
            place("site_tube_port", at, std::move(frames.mesh), rubber, false);
            builder.SetShadows(false);
            place("site_tube_pane", at, std::move(panes.mesh), pane, !sleeve);
            builder.SetShadows(true);
        }
        // What is inside its elbows
        for (size_t k = 0; k + 1 < stations.size(); ++k)
        {
            if (stations[k].turning)
            {
                const glm::vec3 wide{kRadius - 0.25f, 0.0f, kRadius - 0.25f};
                insides.emplace_back(glm::min(stations[k].at, stations[k + 1].at) - wide - glm::vec3(0.0f, 0.05f, 0.0f),
                                     glm::max(stations[k].at, stations[k + 1].at) + wide + glm::vec3(0.0f, kMiddle + kRadius, 0.0f));
            }
        }

        // Its hoops, and the heavier collar at either end
        for (size_t h = 0; h < hoops.size(); ++h)
        {
            const Station& s = hoops[h];
            const bool collar = h == 0 || h + 1 == hoops.size();
            const float wide = collar ? 0.09f : 0.035f;
            const float proud = kOut + (collar ? 0.14f : 0.045f);
            Station a = s;
            Station b = s;
            a.at -= s.along * wide;
            b.at += s.along * wide;
            Surface ring;
            for (int k = 0; k < all; ++k)
            {
                const float u = Round(k);
                const float v = Round(k + 1);
                ring.Quad({On(a, u, proud), On(b, u, proud), On(b, v, proud), On(a, v, proud)}, {Outward(a, u), Outward(b, u), Outward(b, v), Outward(a, v)});
                ring.Flat(On(a, u, kOut - 0.02f), On(a, v, kOut - 0.02f), On(a, v, proud), On(a, u, proud), -s.along);
                ring.Flat(On(b, u, kOut - 0.02f), On(b, v, kOut - 0.02f), On(b, v, proud), On(b, u, proud), s.along);
            }
            place("site_tube_hoop", s.at, std::move(ring.mesh), hoop, false);
        }
        // Stood up off the ground on cradles where there is any under it
        for (const Station& s : feet)
        {
            const float turn = std::atan2(s.along.x, s.along.z);
            for (const float side : {-1.0f, 1.0f})
            {
                const glm::vec3 top = s.at + Across(s) * (side * 1.02f) + glm::vec3(0.0f, kMiddle - std::sqrt(kOut * kOut - 1.02f * 1.02f) + 0.03f, 0.0f);
                const float low = ground ? ground(top.x, top.z) - 0.4f : top.y;
                if (top.y - low < 0.45f)
                {
                    continue;
                }
                Transform leg;
                leg.position = glm::vec3(top.x, (top.y + low) * 0.5f, top.z);
                leg.rotation = glm::angleAxis(turn, glm::vec3(0.0f, 1.0f, 0.0f));
                builder.AddBox("site_tube_leg", leg, {0.18f, top.y - low, 0.18f}, hoop);
                Transform shoe;
                shoe.position = glm::vec3(top.x, low + 0.45f, top.z);
                shoe.rotation = leg.rotation;
                builder.AddMesh("site_tube_leg", shoe, Primitives::Box({0.5f, 0.1f, 0.5f}), hoop, false);
            }
        }
    }
    builder.SetStructure(0);
}
} // namespace pred::SiteTubes
