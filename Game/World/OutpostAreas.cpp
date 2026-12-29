#include "Game/World/OutpostAreas.h"

#include "Game/World/Outpost.h"
#include "Game/World/OutpostHalls.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace pred
{
namespace OutpostAreas
{
using Outpost::BoxColour;
using Outpost::Finish;
using Outpost::kFlood;
using Outpost::kSodium;
using Outpost::kWarm;
using Outpost::Lathe;
using Outpost::Tube;
using Outpost::Random;
using Ground = OutpostGround::Kind;
using OutpostHalls::Shell;
using Sign = KestrelStation::Sign;

namespace
{
constexpr float kTau = 6.2831853f;

struct Entry
{
    Kind kind;
    Size size;
    const char* name;
};
constexpr Entry kEntries[] = {
    {Kind::Garden, {34.0f, 28.0f, false}, "GARDEN"},       {Kind::Market, {30.0f, 20.0f, false}, "MARKET"},
    {Kind::Boneyard, {48.0f, 38.0f, false}, "BREAKERS"},   {Kind::Containers, {46.0f, 36.0f, true}, "FREIGHT"},
    {Kind::Tanks, {38.0f, 26.0f, false}, "FUEL"},          {Kind::Range, {16.0f, 42.0f, false}, "RANGE"},
    {Kind::Solar, {36.0f, 30.0f, false}, "SOLAR"},         {Kind::Comms, {24.0f, 24.0f, true}, "COMMS"},
    {Kind::Vehicles, {36.0f, 20.0f, false}, "VEHICLES"},   {Kind::Power, {32.0f, 22.0f, false}, "POWER"},
    {Kind::Headframe, {34.0f, 26.0f, true}, "SHAFT"},      {Kind::Terrace, {26.0f, 18.0f, false}, "TERRACE"},
    {Kind::Cooling, {38.0f, 22.0f, true}, "COOLING"},      {Kind::Silos, {30.0f, 16.0f, true}, "SILOS"},
    {Kind::Court, {20.0f, 32.0f, false}, "COURT"},         {Kind::Slipway, {26.0f, 50.0f, true}, "SLIPWAY"},
    {Kind::Growhouses, {30.0f, 24.0f, false}, "GROWHOUSES"}, {Kind::Count, {}, ""},
    {Kind::Drill, {34.0f, 30.0f, true}, "DRILL SITE"},     {Kind::Wells, {32.0f, 26.0f, false}, "WELLS"},
    {Kind::OldPad, {38.0f, 36.0f, false}, "PAD 0"}};

glm::vec3 HullPaint(Random& random)
{
    static const glm::vec3 kPaints[] = {{0.58f, 0.57f, 0.52f}, {0.30f, 0.36f, 0.42f}, {0.55f, 0.30f, 0.14f}, {0.34f, 0.38f, 0.32f}, {0.42f, 0.16f, 0.12f}};
    return kPaints[random.Int(0, 4)];
}

// A square bin, from its mouth up: how far each side is from its middle at each height, sheet `thick`
MeshData Bin(const std::vector<glm::vec2>& outline, const glm::vec3& middle, float thick)
{
    MeshData mesh;
    const auto face = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, bool turned)
    {
        const glm::vec3 normal = glm::normalize(glm::cross(b - a, d - a)) * (turned ? -1.0f : 1.0f);
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec3& p : {a, b, c, d})
        {
            mesh.vertices.push_back(MeshVertex{middle + p, normal, {p.x + p.z, p.y}});
        }
        const uint32_t p = turned ? 2 : 1;
        const uint32_t q = turned ? 1 : 2;
        mesh.indices.insert(mesh.indices.end(), {base, base + p, base + q, base, base + (turned ? 3u : 2u), base + (turned ? 2u : 3u)});
    };
    const auto at = [](const glm::vec2& p, int corner)
    {
        const float sx = corner == 0 || corner == 3 ? -1.0f : 1.0f;
        const float sz = corner < 2 ? 1.0f : -1.0f;
        return glm::vec3(sx * p.x, p.y, sz * p.x);
    };
    for (int k = 0; k < 4; ++k)
    {
        const int n = (k + 1) % 4;
        for (size_t i = 0; i + 1 < outline.size(); ++i)
        {
            const glm::vec2 in{thick, 0.0f};
            face(at(outline[i], k), at(outline[i], n), at(outline[i + 1], n), at(outline[i + 1], k), false);
            face(at(outline[i] - in, k), at(outline[i] - in, n), at(outline[i + 1] - in, n), at(outline[i + 1] - in, k), true);
        }
        const glm::vec2 in{thick, 0.0f};
        face(at(outline.back(), k), at(outline.back(), n), at(outline.back() - in, n), at(outline.back() - in, k), false);
        face(at(outline.front(), k), at(outline.front(), n), at(outline.front() - in, n), at(outline.front() - in, k), true);
    }
    return mesh;
}

// Boards on a frame to sit on
void Seat(Works& w, float u, float v, float turn) { w.Prop("bench", {u, 0.0f, v}, turn); }

} // namespace

void Bed(Works& w, const glm::vec4& rect, bool trees, float high)
{
    Random& random = w.kit.random;
    const bool dead = w.kit.style.abandoned;
    constexpr float kEdge = 0.2f;
    w.Box(Finish::Concrete, {rect.x, 0.0f, rect.y}, {rect.z, high, rect.y + kEdge});
    w.Box(Finish::Concrete, {rect.x, 0.0f, rect.w - kEdge}, {rect.z, high, rect.w});
    w.Box(Finish::Concrete, {rect.x, 0.0f, rect.y + kEdge}, {rect.x + kEdge, high, rect.w - kEdge});
    w.Box(Finish::Concrete, {rect.z - kEdge, 0.0f, rect.y + kEdge}, {rect.z, high, rect.w - kEdge});
    w.Box(Finish::Soil, {rect.x + kEdge, 0.0f, rect.y + kEdge}, {rect.z - kEdge, high - 0.09f, rect.w - kEdge});
    // Planted all over, a tree in the middle and one here and there in a long one
    const glm::vec2 lo{rect.x + kEdge + 0.25f, rect.y + kEdge + 0.25f};
    const glm::vec2 hi{rect.z - kEdge - 0.25f, rect.w - kEdge - 0.25f};
    const glm::vec2 middle = (lo + hi) * 0.5f;
    if (trees)
    {
        const bool alongU = hi.x - lo.x > hi.y - lo.y;
        const float length = alongU ? hi.x - lo.x : hi.y - lo.y;
        const int count = std::max(1, static_cast<int>(length / 4.5f));
        for (int i = 0; i < count; ++i)
        {
            const float at = ((static_cast<float>(i) + 0.5f) / static_cast<float>(count) - 0.5f) * length;
            w.Grow(dead ? "dead tree" : "tree", {middle.x + (alongU ? at : 0.0f), high - 0.13f, middle.y + (alongU ? 0.0f : at)}, random.Range(4.2f, 6.5f));
        }
    }
    constexpr float kApart = 0.72f;
    const int across = std::max(1, static_cast<int>(std::ceil((hi.x - lo.x) / kApart)));
    const int down = std::max(1, static_cast<int>(std::ceil((hi.y - lo.y) / kApart)));
    for (int i = 0; i < across * down; ++i)
    {
        const glm::vec2 cell = (glm::vec2(i % across, i / across) + glm::vec2(random.Range(0.25f, 0.75f), random.Range(0.25f, 0.75f))) / glm::vec2(across, down);
        const glm::vec2 at = lo + (hi - lo) * cell;
        const float roll = random.Unit();
        if (!dead || roll < 0.3f)
        {
            w.Grow(roll < 0.45f ? "shrub" : "grass", {at.x, high - 0.13f, at.y}, roll < 0.45f ? random.Range(0.6f, 1.0f) : random.Range(0.5f, 0.8f));
        }
    }
}

namespace
{
void Garden(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    const float mid = size.deep * 0.5f;
    w.Floor(Ground::Plaza, -half, 0.0f, half, size.deep);
    // Beds in the corners round a crossing of paths
    const float inner = 5.2f;
    for (const float su : {-1.0f, 1.0f})
    {
        for (const float sv : {-1.0f, 1.0f})
        {
            const float u0 = su < 0.0f ? -half + 1.2f : 1.8f;
            const float u1 = su < 0.0f ? -1.8f : half - 1.2f;
            const float v0 = sv < 0.0f ? 1.2f : mid + 1.8f;
            const float v1 = sv < 0.0f ? mid - 1.8f : size.deep - 1.2f;
            // Cut back from the middle, in an L
            const float cutU = su < 0.0f ? u1 - inner + 1.8f : u0 + inner - 1.8f;
            const float cutV = sv < 0.0f ? v1 - inner + 1.8f : v0 + inner - 1.8f;
            Bed(w, {std::min(su < 0.0f ? u0 : cutU, su < 0.0f ? cutU : u1), v0, std::max(su < 0.0f ? u0 : cutU, su < 0.0f ? cutU : u1), v1}, true);
            Bed(w, {std::min(su < 0.0f ? cutU + 0.01f : u0, su < 0.0f ? u1 : cutU - 0.01f), sv < 0.0f ? v0 : cutV, std::max(su < 0.0f ? cutU + 0.01f : u0, su < 0.0f ? u1 : cutU - 0.01f), sv < 0.0f ? cutV : v1}, random.Chance(0.4f));
        }
    }
    // In the middle, something off a ship, stood on end
    w.Mesh(Finish::ConcreteDark, Lathe({{2.3f, 0.0f}, {2.3f, 0.35f}, {1.9f, 0.35f}, {1.9f, 0.7f}}, {0.0f, 0.0f, mid}, 0.0f, 8), true);
    if (random.Chance(0.5f))
    {
        EngineBell(w, {0.0f, 0.7f, mid}, 180.0f, 0.0f, 1.45f);
    }
    else
    {
        // A drive's rings, each hung in the next on its pins, what they turned about in the middle
        const auto ring = [&](Finish finish, float r, const glm::mat4& place)
        { w.Mesh(finish, Lathe({{r, -0.12f}, {r + 0.09f, 0.0f}, {r, 0.12f}, {r - 0.14f, 0.12f}, {r - 0.14f, -0.12f}, {r, -0.12f}}, glm::vec3(0.0f), 0.0f, 36), place, false); };
        const auto pin = [&](const glm::mat4& in, const glm::vec3& way, float from, float to)
        {
            for (const float s : {-1.0f, 1.0f})
            {
                w.Rod(Finish::DarkSteel, glm::vec3(in * glm::vec4(way * (s * from), 1.0f)), glm::vec3(in * glm::vec4(way * (s * to), 1.0f)), 0.13f);
            }
        };
        const glm::vec3 x{1.0f, 0.0f, 0.0f};
        const glm::vec3 y{0.0f, 1.0f, 0.0f};
        const glm::vec3 z{0.0f, 0.0f, 1.0f};
        const glm::mat4 middle = glm::translate(glm::mat4(1.0f), {0.0f, 2.9f, mid});
        const glm::mat4 outer = middle * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), x);
        const glm::mat4 turned = middle * glm::rotate(glm::mat4(1.0f), glm::radians(random.Range(25.0f, 60.0f)), y);
        const glm::mat4 second = turned * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), x);
        const glm::mat4 inmost = turned * glm::rotate(glm::mat4(1.0f), glm::radians(random.Range(30.0f, 60.0f)), x);
        ring(Finish::Steel, 1.75f, outer);
        ring(Finish::Warning, 1.32f, second);
        ring(Finish::Steel, 0.9f, inmost);
        pin(middle, y, 1.3f, 1.64f);
        pin(turned, x, 0.88f, 1.2f);
        pin(inmost, z, 0.2f, 0.78f);
        w.Rod(Finish::Rust, glm::vec3(inmost * glm::vec4(0.0f, -0.42f, 0.0f, 1.0f)), glm::vec3(inmost * glm::vec4(0.0f, 0.42f, 0.0f, 1.0f)), 0.5f);
        w.Rod(Finish::DarkSteel, glm::vec3(inmost * glm::vec4(0.0f, -0.5f, 0.0f, 1.0f)), glm::vec3(inmost * glm::vec4(0.0f, 0.5f, 0.0f, 1.0f)), 0.3f);
        // Its cradle on the plinth
        w.Box(Finish::DarkSteel, {-0.75f, 0.7f, mid - 0.2f}, {0.75f, 0.98f, mid + 0.2f});
        for (const float s : {-1.0f, 1.0f})
        {
            w.Beam(Finish::DarkSteel, {s * 0.6f, 0.9f, mid}, {s * 1.18f, 1.52f, mid}, 0.3f, 0.16f);
        }
        w.Box(Finish::DarkSteel, {-0.16f, 0.95f, mid - 0.14f}, {0.16f, 1.2f, mid + 0.14f}, false);
        w.Bump({-1.3f, 0.7f, mid - 0.5f}, {1.3f, 4.7f, mid + 0.5f});
    }
    for (const float s : {-1.0f, 1.0f})
    {
        Seat(w, s * 3.6f, mid - 3.4f, s > 0.0f ? -45.0f : 45.0f);
        Seat(w, s * 3.6f, mid + 3.4f, s > 0.0f ? -135.0f : 135.0f);
        w.Post({s * (half - 0.6f), 0.0f, mid + s * 0.4f}, {-s * 0.9f, 0.0f, 0.0f}, 4.6f, kWarm, 24.0f, 14.0f);
    }
    w.Prop("bin", {4.6f, 0.0f, mid - 0.9f}, 0.0f);
}

// A stall: a counter under a striped awning on four posts
void Stall(Works& w, float u, float v, const glm::vec3& paint, int goods)
{
    Random& random = w.kit.random;
    constexpr float kHalf = 1.9f;
    constexpr float kDeep = 2.6f;
    for (const float su : {-1.0f, 1.0f})
    {
        for (const float sv : {0.0f, 1.0f})
        {
            w.Round(Finish::DarkSteel, {u + su * (kHalf - 0.08f), 0.0f, v + 0.1f + sv * (kDeep - 0.2f)}, 0.08f, sv > 0.0f ? 2.35f : 2.75f);
        }
    }
    // The awning, in stripes
    constexpr int kStripes = 8;
    const float wide = 2.0f * kHalf / static_cast<float>(kStripes);
    const float fall = std::atan2(0.4f, kDeep) * 57.29578f;
    for (int i = 0; i < kStripes; ++i)
    {
        const float at = u - kHalf + wide * (static_cast<float>(i) + 0.5f);
        w.Turned(i % 2 == 0 ? Finish::White : Finish::Orange, {at, 2.6f, v + kDeep * 0.5f - 0.25f}, {wide, 0.04f, kDeep + 0.7f}, {fall, 0.0f, 0.0f}, false);
        (void)paint;
    }
    w.Box(Finish::Wood, {u - kHalf + 0.15f, 0.9f, v + 0.12f}, {u + kHalf - 0.15f, 0.98f, v + 0.85f});
    w.Box(Finish::PanelDark, {u - kHalf + 0.2f, 0.0f, v + 0.2f}, {u + kHalf - 0.2f, 0.9f, v + 0.28f});
    for (const float su : {-1.0f, 1.0f})
    {
        w.Box(Finish::PanelDark, {u + su * (kHalf - 0.24f) - 0.04f, 0.0f, v + 0.28f}, {u + su * (kHalf - 0.24f) + 0.04f, 0.9f, v + 0.8f}, false);
    }
    static constexpr const char* kGoods[] = {"tote", "carton_a", "toolbox", "jerrycan", "carton_b", "sacks"};
    for (int i = 0; i < 4; ++i)
    {
        w.Prop(kGoods[(goods + i) % 6], {u - 1.2f + 0.8f * static_cast<float>(i), 0.98f, v + 0.5f}, random.Range(-12.0f, 12.0f), false);
    }
    w.Prop("shelving", {u, 0.0f, v + kDeep - 0.4f}, 0.0f);
}

void Market(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Plaza, -half, 0.0f, half, size.deep);
    const glm::vec3 paint{0.78f, 0.38f, 0.12f};
    // Two rows facing one another
    int goods = random.Int(0, 5);
    for (float u = -half + 3.4f; u < half - 3.0f; u += 5.2f)
    {
        if (random.Chance(0.88f))
        {
            Stall(w, u, size.deep - 4.0f, paint, goods++);
        }
    }
    for (const float side : {-1.0f, 1.0f})
    {
        // At the ends, somewhere to sit and eat
        w.Prop("table", {side * (half - 4.0f), 0.0f, 5.2f}, random.Range(-20.0f, 20.0f));
        const float u = side * (half - 9.0f);
        w.Prop("table", {u, 0.0f, 4.4f}, random.Range(-20.0f, 20.0f));
        // A parasol over the second
        w.Mesh(Finish::DarkSteel, Lathe({{0.24f, 0.0f}, {0.24f, 0.05f}, {0.05f, 0.08f}, {0.035f, 0.12f}, {0.035f, 2.7f}, {0.09f, 2.74f}, {0.09f, 2.82f}, {0.0f, 2.92f}}, {u, 0.0f, 4.4f}, 0.0f, 16));
        for (int k = 0; k < 8; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 8.0f;
            const glm::vec3 way{std::sin(a), 0.0f, std::cos(a)};
            w.Rod(Finish::Steel, glm::vec3(u, 2.75f, 4.4f) + way * 0.06f, glm::vec3(u, 2.31f, 4.4f) + way * 1.62f, 0.02f);
            w.Rod(Finish::Steel, glm::vec3(u, 2.15f, 4.4f) + way * 0.03f, glm::vec3(u, 2.51f, 4.4f) + way * 0.9f, 0.016f);
        }
        MeshData shade = Lathe({{1.7f, 2.3f}, {0.05f, 2.78f}}, {u, 0.0f, 4.4f}, 0.03f, 8);
        w.Mesh(Finish::Orange, std::move(shade));
    }
    w.Prop("vending", {0.0f, 0.0f, 7.4f}, 0.0f);
    w.Prop("bin", {1.0f, 0.0f, 7.0f}, 0.0f);
    // Lamps strung over it, post to post
    for (const float v : {2.0f, 11.0f})
    {
        for (const float u : {-half + 0.8f, 0.0f, half - 0.8f})
        {
            w.Mesh(Finish::DarkSteel, Lathe({{0.16f, 0.0f}, {0.16f, 0.03f}, {0.062f, 0.05f}, {0.05f, 4.4f}}, {u, 0.0f, v}, 0.0f, 16));
            w.Ball(Finish::DarkSteel, {u, 4.42f, v}, 0.13f);
            w.Bump({u - 0.06f, 0.0f, v - 0.06f}, {u + 0.06f, 4.4f, v + 0.06f});
        }
        for (const float side : {-1.0f, 1.0f})
        {
            const float a = side < 0.0f ? -half + 0.8f : 0.0f;
            const float b = side < 0.0f ? 0.0f : half - 0.8f;
            w.Strand({a, 4.36f, v}, {b, 4.36f, v}, 0.7f);
            // And from this row over to the other
            w.Strand({v < 5.0f ? a : b, 4.34f, 2.0f}, {v < 5.0f ? b : a, 4.34f, 11.0f}, 0.95f);
            w.Lamp({(a + b) * 0.5f, 3.3f, v}, {0.0f, -1.0f, 0.0f}, kWarm, 16.0f, 11.0f, 120.0f, 170.0f, false);
        }
    }
}

void Boneyard(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Gravel, -half, 0.0f, half, size.deep);
    // The biggest across the back, cut in two
    const glm::vec3 paint = HullPaint(random);
    HullPiece(w, {-half + 11.0f, 0.0f, size.deep - 7.0f}, 90.0f + random.Range(-6.0f, 6.0f), 3.9f, 13.0f, 40.0f, paint);
    HullPiece(w, {half - 12.0f, 0.0f, size.deep - 8.5f}, 78.0f, 3.9f, 9.0f, 95.0f, paint);
    HullPiece(w, {half - 8.0f, 0.0f, 9.0f}, random.Range(10.0f, 40.0f), 2.6f, 7.0f, 130.0f, HullPaint(random));
    EngineBell(w, {-half + 6.0f, 0.0f, 8.0f}, 180.0f, 0.0f, 2.1f);
    EngineBell(w, {-half + 12.5f, 1.3f, 9.4f}, 90.0f, random.Range(0.0f, 360.0f), 1.4f);
    // A leg off one
    w.Beam(Finish::Steel, {-2.0f, 0.35f, 12.0f}, {2.6f, 0.55f, 14.0f}, 0.5f, 0.5f, true);
    w.Beam(Finish::DarkSteel, {2.4f, 0.55f, 13.9f}, {4.2f, 0.45f, 13.2f}, 0.3f, 0.3f, true);
    w.Turned(Finish::DarkSteel, {4.4f, 0.75f, 13.1f}, {1.5f, 0.2f, 1.5f}, {72.0f, 30.0f, 0.0f});
    // Plates leaning on a rack
    for (int i = 0; i < 6; ++i)
    {
        const float u = -3.5f + 1.35f * static_cast<float>(i);
        const float high = random.Range(1.9f, 2.4f);
        w.Turned(i % 3 == 1 ? Finish::Rust : i % 2 == 0 ? Finish::PanelDark : Finish::White, {u, high * 0.485f, 4.6f + 0.08f * static_cast<float>(i % 2)}, {1.2f, high, 0.05f}, {-14.0f, 0.0f, 0.0f}, false);
    }
    w.Bump({-4.2f, 0.0f, 4.1f}, {4.0f, 2.2f, 5.3f});
    w.Rod(Finish::DarkSteel, {-4.3f, 1.55f, 4.98f}, {4.0f, 1.55f, 4.98f}, 0.08f);
    for (const float u : {-4.2f, 0.0f, 3.9f})
    {
        w.Rod(Finish::DarkSteel, {u, 0.0f, 5.5f}, {u, 1.62f, 4.98f}, 0.08f);
    }
    // Cut up small
    for (int i = 0; i < 14; ++i)
    {
        const float u = 11.0f + random.Range(-2.4f, 2.4f);
        const float v = 16.5f + random.Range(-2.0f, 2.0f);
        w.Turned(random.Chance(0.4f) ? Finish::Rust : Finish::DarkSteel, {u, 0.0f, v}, {random.Range(0.5f, 2.0f), random.Range(0.05f, 0.3f), random.Range(0.3f, 1.2f)},
                 {random.Range(-32.0f, 32.0f), random.Range(0.0f, 180.0f), random.Range(-26.0f, 26.0f)}, false);
        // Down on the ground by its lowest corner
        ModelPart& piece = w.kit.out.dressing.parts.back();
        const glm::mat4 lies = piece.LocalMatrix();
        piece.position.y += (std::abs(lies[0].y) * piece.size.x + std::abs(lies[1].y) * piece.size.y + std::abs(lies[2].y) * piece.size.z) * 0.5f - 0.03f;
    }
    w.Bump({9.0f, 0.0f, 14.8f}, {13.0f, 0.8f, 18.2f});
    w.Prop("gas_bottles", {-5.4f, 0.0f, 5.0f}, 20.0f);
    w.Prop("pad_gas_rack", {-7.0f, 0.0f, 13.5f}, 30.0f);
    w.Prop("pad_tool_chest", {-1.4f, 0.0f, 17.0f}, 150.0f);
    w.Post({-half + 1.0f, 0.0f, size.deep * 0.5f}, {1.6f, 0.0f, 0.0f}, 7.5f, kFlood, 60.0f, 24.0f);
    w.Post({half - 1.0f, 0.0f, size.deep * 0.45f}, {-1.6f, 0.0f, 0.0f}, 7.5f, kFlood, 60.0f, 24.0f);
}

void Containers(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    // Stacks in a maze of alleys
    constexpr float kLong = 12.19f;
    constexpr float kHigh = 2.59f;
    constexpr float kLane = 2.5f;
    const float v0 = 7.4f;
    for (int row = 0; row < 2; ++row)
    {
        const float v = v0 + kLong * 0.5f + static_cast<float>(row) * (kLong + 2.6f);
        int across = 0;
        for (float u = -half + 2.0f; u < half - 1.4f; ++across)
        {
            const bool alley = across % 3 == 2;
            if (alley)
            {
                u += kLane;
                continue;
            }
            const int high = random.Chance(0.12f) ? 0 : random.Int(1, 3);
            const bool open = high > 0 && random.Chance(0.3f);
            for (int h = 0; h < high; ++h)
            {
                const glm::vec3 at{u, kHigh * static_cast<float>(h), v};
                if (h == 0 && open)
                {
                    // Its doors to the aisle
                    w.OpenContainer(at, row == 0 ? 0.0f : 180.0f, BoxColour(random), kLong);
                    if (random.Chance(0.6f))
                    {
                        w.Prop(random.Chance(0.5f) ? "pallet_a" : "scene_bedroll", {u, 0.16f, v + (row == 0 ? -3.6f : 3.6f)}, random.Range(-15.0f, 15.0f));
                    }
                }
                else
                {
                    w.Container(at, random.Chance(0.5f) ? 0.0f : 180.0f, BoxColour(random), kLong);
                }
            }
            u += 2.62f;
        }
    }
    w.Vehicle("loader", {-half + 4.0f, 0.0f, 3.4f}, -70.0f);
    w.Vehicle("hauler", {half - 8.0f, 0.0f, 3.2f}, 90.0f);
    for (const float s : {-1.0f, 1.0f})
    {
        w.Post({s * (half - 0.4f), 0.0f, 1.0f}, {-s * 1.8f, 0.0f, 1.0f}, 8.0f, kFlood, 60.0f, 24.0f);
    }
}

void Tanks(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    // A bund round them, steps over it
    const glm::vec4 bund{-half + 1.0f, 6.0f, half - 9.0f, size.deep - 1.0f};
    constexpr float kHigh = 0.85f;
    const float way = (bund.x + bund.z) * 0.5f;
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {bund.x, bund.y}, {bund.z, bund.y}, 0.0f, kHigh, 0.24f, {{way - 0.75f, way + 0.75f, 0.0f, kHigh, false, false}});
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {bund.x, bund.w}, {bund.z, bund.w}, 0.0f, kHigh, 0.24f, {}, -1.0f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {bund.x, bund.y + 0.12f}, {bund.x, bund.w - 0.12f}, 0.0f, kHigh, 0.24f, {}, 1.0f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {bund.z, bund.y + 0.12f}, {bund.z, bund.w - 0.12f}, 0.0f, kHigh, 0.24f, {}, -1.0f);
    const float mid = (bund.y + bund.w) * 0.5f;
    const bool big = random.Chance(0.5f);
    if (big)
    {
        w.Prop("tank_c", {bund.x + 5.2f, 0.0f, mid + 1.0f}, 180.0f);
        w.Prop("tank_c", {bund.x + 13.0f, 0.0f, mid + 1.0f}, 180.0f);
        w.Prop("tank_a", {bund.z - 3.4f, 0.0f, mid + 4.4f}, 180.0f);
        w.Prop("tank_a", {bund.z - 3.4f, 0.0f, mid - 1.4f}, 180.0f);
    }
    else
    {
        for (int i = 0; i < 4; ++i)
        {
            w.Prop("tank_b", {bund.x + 4.0f + 5.8f * static_cast<float>(i), 0.0f, mid + (i % 2 == 0 ? 3.4f : -1.6f)}, 180.0f);
        }
    }
    // Two of them lying on saddles outside it, the pumps and where the bowsers fill
    for (const float v : {9.5f, 15.0f})
    {
        const float u = half - 4.6f;
        w.Rod(Finish::Shell, {u - 3.2f, 1.75f, v}, {u + 3.2f, 1.75f, v}, 2.4f, true);
        for (const float end : {-1.0f, 1.0f})
        {
            w.Rod(Finish::Trim, {u + end * 3.19f, 1.75f, v}, {u + end * 3.42f, 1.75f, v}, 1.9f);
            w.Box(Finish::ConcreteDark, {u + end * 2.0f - 0.25f, 0.0f, v - 1.0f}, {u + end * 2.0f + 0.25f, 0.82f, v + 1.0f});
        }
        w.Pipe(Finish::Steel, {{u - 2.7f, 0.7f, v}, {u - 2.7f, 0.45f, v}, {bund.z + 0.04f, 0.45f, v}}, 0.16f, 0.16f);
        w.Flange({u - 3.0f, 0.45f, v}, {1.0f, 0.0f, 0.0f}, 0.16f);
        w.Flange({bund.z + 0.2f, 0.45f, v}, {1.0f, 0.0f, 0.0f}, 0.16f);
    }
    w.Prop("pump", {half - 4.0f, 0.0f, 20.5f}, 0.0f);
    w.Prop("pump", {half - 6.0f, 0.0f, 20.5f}, 0.0f);
    w.Vehicle("tanker", {-3.0f, 0.0f, 3.0f}, 90.0f);
    w.Prop("pad_fire_point", {half - 1.4f, 0.0f, 5.2f}, 0.0f);
    w.Prop("pad_hose_reel", {4.6f, 0.0f, 4.6f}, 0.0f);
    w.Post({bund.x - 0.5f, 0.0f, 4.6f}, {1.2f, 0.0f, 0.6f}, 6.5f, kSodium, 42.0f, 20.0f);
    w.Post({half - 0.5f, 0.0f, 18.0f}, {-1.4f, 0.0f, 0.0f}, 6.5f, kSodium, 42.0f, 20.0f);
}

void Range(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, 7.0f);
    w.Floor(Ground::Gravel, -half, 7.0f, half, size.deep);
    // A roof over where it is shot from, a bench to each lane
    const int lanes = 4;
    for (const float s : {-1.0f, 1.0f})
    {
        for (const float v : {1.2f, 5.8f})
        {
            w.Box(Finish::DarkSteel, {s * (half - 0.6f) - 0.1f, 0.0f, v - 0.1f}, {s * (half - 0.6f) + 0.1f, 2.9f + (v < 3.0f ? 0.42f : 0.0f), v + 0.1f});
        }
    }
    w.Turned(Finish::Roofing, {0.0f, 3.2f, 3.5f}, {size.wide - 0.4f, 0.12f, 6.4f}, {std::atan2(0.42f, 4.6f) * 57.29578f, 0.0f, 0.0f});
    for (int i = 0; i < lanes; ++i)
    {
        const float u = (static_cast<float>(i) - 1.5f) * (size.wide - 2.4f) / static_cast<float>(lanes);
        w.Box(Finish::Wood, {u - 0.9f, 0.92f, 5.9f}, {u + 0.9f, 1.0f, 6.6f});
        for (const float s : {-1.0f, 1.0f})
        {
            w.Box(Finish::DarkSteel, {u + s * 0.8f - 0.04f, 0.0f, 5.95f}, {u + s * 0.8f + 0.04f, 0.92f, 6.55f}, false);
        }
        // Its steel, nearer and farther
        for (int t = 0; t < 3; ++t)
        {
            const float v = 14.0f + 8.5f * static_cast<float>(t) + random.Range(-1.0f, 1.0f);
            const float at = u + random.Range(-0.8f, 0.8f);
            w.Box(Finish::DarkSteel, {at - 0.45f, 0.0f, v - 0.25f}, {at + 0.45f, 0.06f, v + 0.25f}, false);
            w.Round(Finish::DarkSteel, {at, 0.05f, v}, 0.06f, 1.05f, false);
            if ((i + t) % 2 == 0)
            {
                w.Rod(Finish::White, {at, 1.42f, v - 0.06f}, {at, 1.42f, v - 0.03f}, 0.7f, true);
                w.Rod(Finish::Red, {at, 1.42f, v - 0.066f}, {at, 1.42f, v - 0.05f}, 0.3f);
            }
            else
            {
                w.Box(Finish::White, {at - 0.22f, 0.95f, v - 0.06f}, {at + 0.22f, 1.6f, v - 0.03f});
                w.Box(Finish::White, {at - 0.1f, 1.62f, v - 0.06f}, {at + 0.1f, 1.86f, v - 0.03f});
            }
        }
        w.Sign(std::to_string(i + 1), {u, 3.05f, 0.55f}, 0.0f, 0.4f, Sign::Style::Painted, 0.8f);
        for (const float s : {-0.3f, 0.3f})
        {
            w.Rod(Finish::DarkSteel, {u + s, 2.9f, 0.575f}, {u + s, 3.43f, 0.575f}, 0.03f);
        }
    }
    // Earth banked up behind and either side
    const auto bank = [&](const glm::vec4& foot, const glm::vec4& crest, float high)
    {
        MeshData mesh;
        const glm::vec3 f[4] = {{foot.x, 0.0f, foot.y}, {foot.z, 0.0f, foot.y}, {foot.z, 0.0f, foot.w}, {foot.x, 0.0f, foot.w}};
        const glm::vec3 c[4] = {{crest.x, high, crest.y}, {crest.z, high, crest.y}, {crest.z, high, crest.w}, {crest.x, high, crest.w}};
        const auto face = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& d, const glm::vec3& e)
        {
            const glm::vec3 n = glm::normalize(glm::cross(b - a, e - a));
            const glm::vec3 normal = n.y < 0.0f ? -n : n;
            const auto base = static_cast<uint32_t>(mesh.vertices.size());
            for (const glm::vec3& p : {a, b, d, e})
            {
                mesh.vertices.push_back(MeshVertex{p, normal, {0.0f, 0.0f}});
            }
            if (n.y < 0.0f)
            {
                mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            }
        };
        for (int i = 0; i < 4; ++i)
        {
            face(f[i], f[(i + 1) % 4], c[(i + 1) % 4], c[i]);
        }
        face(c[0], c[1], c[2], c[3]);
        w.Mesh(Finish::Soil, std::move(mesh), true);
    };
    bank({-half, size.deep - 5.0f, half, size.deep}, {-half + 1.2f, size.deep - 2.2f, half - 1.2f, size.deep - 1.2f}, 3.4f);
    for (const float s : {-1.0f, 1.0f})
    {
        // Sleepers down its sides
        for (int k = 0; k < 4; ++k)
        {
            w.Box(Finish::Wood, {s * (half - 0.15f) - 0.1f, 0.45f * static_cast<float>(k), 7.2f}, {s * (half - 0.15f) + 0.1f, 0.45f * static_cast<float>(k) + 0.43f, size.deep - 5.2f});
        }
        for (float v = 8.0f; v < size.deep - 5.0f; v += 3.6f)
        {
            w.Box(Finish::DarkSteel, {s * (half - 0.02f) - 0.05f, 0.0f, v - 0.06f}, {s * (half - 0.02f) + 0.05f, 1.95f, v + 0.06f}, false);
        }
    }
    w.Prop("ammo_crate", {-half + 1.4f, 0.0f, 2.4f}, 90.0f);
    w.Lamp({0.0f, 2.9f, 4.0f}, {0.0f, -1.0f, 0.0f}, kWarm, 18.0f, 12.0f, 110.0f, 165.0f, true, 0.16f);
    w.Lamp({0.0f, 2.95f, 6.7f}, {0.0f, -0.12f, 1.0f}, kFlood, 120.0f, 40.0f, 40.0f, 75.0f, true, 0.12f);
}

void Solar(Works& w, const Size& size)
{
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Gravel, -half, 0.0f, half, size.deep);
    for (float v = 4.0f; v < size.deep - 2.0f; v += 5.2f)
    {
        for (float u = -half + 3.0f; u <= half - 3.0f + 0.01f; u += 4.0f)
        {
            if (std::abs(u) < 1.8f || (w.kit.style.abandoned && w.kit.random.Chance(0.2f)))
            {
                continue; // The way through
            }
            w.Prop("solar_bay", {u, 0.0f, v}, 180.0f);
        }
    }
    w.Box(Finish::Panel, {half - 1.9f, 0.0f, 0.4f}, {half - 0.5f, 1.7f, 1.3f});
    w.Box(Finish::Trim, {half - 1.95f, 1.7f, 0.35f}, {half - 0.45f, 1.78f, 1.35f}, false);
    w.Post({0.0f, 0.0f, 1.2f}, {0.0f, 0.0f, 1.0f}, 5.0f, kSodium, 26.0f, 16.0f);
}

void Comms(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    // A lattice mast, stayed
    const float high = std::round(random.Range(24.0f, 38.0f) / 3.0f) * 3.0f;
    const float mid = size.deep * 0.55f;
    constexpr float kFoot = 1.5f;
    const auto leg = [&](int i, float y)
    {
        const float r = glm::mix(kFoot, 0.45f, y / high);
        const float a = kTau * static_cast<float>(i) / 3.0f;
        return glm::vec3(r * std::sin(a), y, mid + r * std::cos(a));
    };
    for (int i = 0; i < 3; ++i)
    {
        w.Rod(i == 0 ? Finish::Steel : Finish::Steel, leg(i, 0.0f), leg(i, high), 0.16f, true);
        for (float y = 0.0f; y < high - 0.5f; y += 3.0f)
        {
            w.Rod(Finish::Steel, leg(i, y), leg((i + 1) % 3, y + 3.0f), 0.06f);
            w.Rod(Finish::Steel, leg(i, y + 3.0f), leg((i + 1) % 3, y + 3.0f), 0.06f);
        }
        const glm::vec3 foot = leg(i, 0.0f);
        w.Box(Finish::ConcreteDark, foot - glm::vec3(0.4f, 0.0f, 0.4f), foot + glm::vec3(0.4f, 0.25f, 0.4f), false);
        // Its stays
        const float a = kTau * static_cast<float>(i) / 3.0f;
        const glm::vec3 anchor{std::sin(a) * (half - 1.6f), 0.35f, mid + std::cos(a) * std::min(half - 1.6f, size.deep - mid - 1.4f)};
        for (const float y : {high * 0.55f, high - 0.5f})
        {
            w.Rod(Finish::DarkSteel, anchor, {0.0f, y, mid}, 0.035f);
        }
        w.Box(Finish::ConcreteDark, {anchor.x - 0.5f, 0.0f, anchor.z - 0.5f}, {anchor.x + 0.5f, 0.4f, anchor.z + 0.5f});
    }
    w.Bump({-0.9f, 0.0f, mid - 0.9f}, {0.9f, 3.0f, mid + 0.9f});
    w.Beacon({0.0f, high, mid});
    // Plates across it for what is made fast to it
    for (const float t : {0.5f, 0.55f, 0.72f, 1.0f - 0.5f / high})
    {
        w.Round(Finish::DarkSteel, {0.0f, high * t - 0.05f, mid}, glm::mix(kFoot, 0.45f, t) * 2.0f + 0.12f, 0.1f, false);
    }
    // Dishes up it, and two on stands of their own
    for (const float y : {high * 0.5f, high * 0.72f})
    {
        const float turn = random.Range(0.0f, 360.0f);
        MeshData dish = Lathe({{0.05f, 0.0f}, {0.5f, 0.06f}, {0.95f, 0.26f}, {1.2f, 0.46f}}, glm::vec3(0.0f), 0.04f, 20);
        const glm::mat4 place = glm::translate(glm::mat4(1.0f), {0.0f, y, mid}) * glm::rotate(glm::mat4(1.0f), glm::radians(turn), glm::vec3(0.0f, 1.0f, 0.0f)) *
                                glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, 1.0f}) * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        w.Mesh(Finish::White, dish, place, false);
        const glm::vec3 out{std::sin(glm::radians(turn)), 0.0f, std::cos(glm::radians(turn))};
        w.Rod(Finish::DarkSteel, {0.0f, y, mid}, glm::vec3(0.0f, y, mid) + out * 1.06f, 0.12f);
    }
    for (const float s : {-1.0f, 1.0f})
    {
        w.Box(Finish::Concrete, {s * (half - 3.4f) - 1.6f, 0.0f, 3.0f}, {s * (half - 3.4f) + 1.6f, 0.3f, 6.2f});
        w.Prop("roof_dish", {s * (half - 3.4f), 0.28f, 4.7f}, random.Range(0.0f, 360.0f));
    }
    Works hut = w;
    hut.origin = w.Ground(-half + 5.0f, size.deep - 5.4f);
    OutpostHalls::Cabin(hut, 5.6f, 4.0f, OutpostHalls::Room::Comms, {});
    w.Post({half - 1.0f, 0.0f, size.deep - 2.0f}, {-1.2f, 0.0f, -0.8f}, 5.5f, kSodium, 30.0f, 17.0f);
}

void Vehicles(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    // Bays marked out, some of them under a roof
    constexpr float kBay = 4.4f;
    const int bays = static_cast<int>((size.wide - 1.0f) / kBay);
    const float from = -kBay * static_cast<float>(bays) * 0.5f;
    for (int i = 0; i <= bays; ++i)
    {
        const float u = from + kBay * static_cast<float>(i);
        w.Floor(Ground::White, u - 0.06f, size.deep - 10.5f, u + 0.06f, size.deep - 1.0f);
    }
    w.Floor(Ground::Dark, -half, 0.0f, half, size.deep);
    static constexpr const char* kKinds[] = {"hauler", "crawler", "tanker", "carrier", "mule", "sled"};
    for (int i = 0; i < bays; ++i)
    {
        if (random.Chance(0.62f))
        {
            const float u = from + kBay * (static_cast<float>(i) + 0.5f);
            const bool nosed = random.Chance(0.6f);
            w.Vehicle(kKinds[random.Int(0, 5)], {u, 0.0f, size.deep - 6.4f}, nosed ? 0.0f : 180.0f);
        }
    }
    const int covered = bays / 2;
    const bool right = random.Chance(0.5f);
    const float u0 = right ? from + kBay * static_cast<float>(bays - covered) : from;
    const float u1 = u0 + kBay * static_cast<float>(covered);
    for (int i = 0; i <= covered; ++i)
    {
        const float u = u0 + kBay * static_cast<float>(i);
        w.Box(Finish::DarkSteel, {u - 0.11f, 0.0f, size.deep - 1.1f}, {u + 0.11f, 4.95f, size.deep - 0.88f});
        w.Beam(Finish::DarkSteel, {u, 4.9f, size.deep - 0.7f}, {u, 5.5f, size.deep - 9.6f}, 0.16f, 0.3f);
        w.Beam(Finish::DarkSteel, {u, 3.0f, size.deep - 1.0f}, {u, 5.12f, size.deep - 4.2f}, 0.12f, 0.14f);
    }
    w.Turned(Finish::Roofing, {(u0 + u1) * 0.5f, 5.4f, size.deep - 5.2f}, {u1 - u0 + 0.8f, 0.1f, 9.4f}, {std::atan2(0.6f, 8.9f) * 57.29578f, 0.0f, 0.0f});
    w.Roof(u0, size.deep - 9.8f, u1, size.deep - 0.6f, 5.0f, true);
    w.Lamp({(u0 + u1) * 0.5f, 5.0f, size.deep - 5.5f}, {0.0f, -1.0f, 0.0f}, kFlood, 34.0f, 15.0f, 110.0f, 160.0f, true, 0.3f);
    w.Post({right ? -half + 0.6f : half - 0.6f, 0.0f, 6.0f}, {right ? 1.4f : -1.4f, 0.0f, 1.0f}, 7.0f, kSodium, 45.0f, 21.0f);
    // Where they are charged and washed down
    for (int i = 0; i < covered; ++i)
    {
        const float u = u0 + kBay * (static_cast<float>(i) + 0.5f);
        w.Box(Finish::White, {u - 0.3f, 0.0f, size.deep - 0.8f}, {u + 0.3f, 1.55f, size.deep - 0.4f});
        w.Box(Finish::LitBlue, {u - 0.18f, 1.2f, size.deep - 0.812f}, {u + 0.18f, 1.36f, size.deep - 0.79f}, false);
    }
}

void Power(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    // Three sets in their housings, each with its stack
    for (int i = 0; i < 3; ++i)
    {
        const float u = -half + 5.2f + 6.4f * static_cast<float>(i);
        const float v = 11.5f;
        w.Box(Finish::ConcreteDark, {u - 2.3f, 0.0f, v - 5.0f}, {u + 2.3f, 0.3f, v + 5.0f});
        w.Box(Finish::Panel, {u - 1.9f, 0.3f, v - 4.4f}, {u + 1.9f, 3.3f, v + 4.2f});
        w.Box(Finish::Trim, {u - 1.98f, 3.3f, v - 4.48f}, {u + 1.98f, 3.42f, v + 4.28f}, false);
        for (int k = 0; k < 6; ++k)
        {
            // Louvres
            const float y = 0.9f + 0.32f * static_cast<float>(k);
            w.Box(Finish::DarkSteel, {u - 1.94f, y, v - 3.4f}, {u + 1.94f, y + 0.16f, v - 0.6f}, false);
        }
        w.Box(Finish::PanelDark, {u - 0.6f, 0.34f, v - 4.44f}, {u + 0.6f, 2.4f, v - 4.38f}, false);
        w.Box(Finish::Warning, {u - 1.92f, 0.45f, v + 1.0f}, {u + 1.92f, 0.75f, v + 3.4f}, false);
        w.Round(Finish::Steel, {u, 3.4f, v + 2.6f}, 0.75f, 4.6f);
        w.Round(Finish::DarkSteel, {u, 7.9f, v + 2.6f}, 0.9f, 0.3f, false);
        if (random.Chance(0.8f))
        {
            w.Steam({u, 8.4f, v + 2.6f}, 0.5f);
        }
        w.Prop("roof_unit_a", {u, 3.42f, v - 2.0f}, 90.0f, false);
        // Its cable away to the switchgear
        w.Pipe(Finish::Rubber, {{u, 0.55f, v - 4.3f}, {u, 0.55f, v - 5.3f}, {u, 0.07f, v - 5.7f}, {u, 0.07f, 4.7f}}, 0.14f, 0.25f);
    }
    // In a trench under plates, to be walked over
    w.Box(Finish::DarkSteel, {-half + 4.7f, -0.05f, 4.0f}, {half - 4.9f, 0.04f, 4.8f});
    // The switchyard, its insulators
    const float u = half - 5.4f;
    for (int i = 0; i < 2; ++i)
    {
        const float v = 9.0f + 7.0f * static_cast<float>(i);
        w.Box(Finish::ConcreteDark, {u - 2.2f, 0.0f, v - 1.8f}, {u + 2.2f, 0.25f, v + 1.8f});
        w.Box(Finish::Shell, {u - 1.5f, 0.25f, v - 1.1f}, {u + 1.5f, 2.4f, v + 1.1f});
        for (float k = -1.2f; k < 1.3f; k += 0.4f)
        {
            w.Box(Finish::DarkSteel, {u + k - 0.05f, 0.5f, v - 1.5f}, {u + k + 0.05f, 2.2f, v + 1.5f}, false);
        }
        for (const float k : {-0.9f, 0.0f, 0.9f})
        {
            w.Mesh(Finish::Rust, Lathe({{0.13f, 0.0f}, {0.13f, 0.1f}, {0.2f, 0.16f}, {0.11f, 0.24f}, {0.2f, 0.34f}, {0.11f, 0.42f}, {0.2f, 0.52f}, {0.08f, 0.62f}, {0.08f, 0.8f}}, {u + k, 2.4f, v}, 0.0f, 12));
            w.Rod(Finish::DarkSteel, {u + k, 3.18f, v}, {u + k, 5.0f, i == 0 ? v + 1.6f : v - 1.6f}, 0.03f);
        }
    }
    for (const float s : {-1.0f, 1.0f})
    {
        w.Box(Finish::Steel, {u + s * 2.2f - 0.12f, 0.0f, 12.4f}, {u + s * 2.2f + 0.12f, 5.1f, 12.64f});
    }
    w.Box(Finish::Steel, {u - 2.32f, 5.1f, 10.4f}, {u + 2.32f, 5.3f, 14.6f}, false);
    w.Pipe(Finish::Rubber, {{u, 0.09f, 4.6f}, {u, 0.09f, 7.0f}, {u, 0.62f, 7.4f}, {u, 0.62f, 8.0f}}, 0.18f, 0.3f);
    // Fenced off, a gate in the front of it
    const float f0 = u - 2.75f;
    const float f1 = u + 2.75f;
    w.FenceRun({f1, 0.0f, 6.3f}, {f1, 0.0f, 18.8f});
    w.FenceRun({f1, 0.0f, 18.8f}, {f0, 0.0f, 18.8f});
    w.FenceRun({f0, 0.0f, 18.8f}, {f0, 0.0f, 6.3f});
    w.FenceRun({f0, 0.0f, 6.3f}, {f1, 0.0f, 6.3f}, "fence_mid_", 1.1f);
    w.Post({-half + 0.8f, 0.0f, 3.0f}, {1.2f, 0.0f, 0.8f}, 6.0f, kSodium, 40.0f, 19.0f);
    w.Post({half - 0.6f, 0.0f, 5.0f}, {-1.2f, 0.0f, 0.8f}, 6.0f, kSodium, 40.0f, 19.0f);
}

void Headframe(Works& w, const Size& size)
{
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    // The shaft's tower and its wheels, legs raked back to stand before the winder house
    const float house = size.deep - 4.2f;
    const float u = -half + 8.0f;
    const float v = 9.0f;
    constexpr float kHigh = 19.0f;
    for (const float su : {-1.0f, 1.0f})
    {
        w.Beam(Finish::Steel, {u + su * 2.2f, 0.0f, v - 2.2f}, {u + su * 1.5f, kHigh, v - 1.2f}, 0.4f, 0.4f, true);
        w.Beam(Finish::Steel, {u + su * 2.2f, 0.0f, v + 2.2f}, {u + su * 1.5f, kHigh, v + 1.2f}, 0.4f, 0.4f, true);
        w.Beam(Finish::Steel, {u + su * 2.6f, 0.0f, house - 4.7f}, {u + su * 1.5f, kHigh - 0.4f, v + 1.3f}, 0.4f, 0.4f, true);
        for (float y = 3.0f; y < kHigh - 1.0f; y += 3.6f)
        {
            const float t0 = y / kHigh;
            const float t1 = std::min(1.0f, (y + 3.6f) / kHigh);
            const auto at = [&](float t, float sv) { return glm::vec3(u + su * glm::mix(2.2f, 1.5f, t), kHigh * t, v + sv * glm::mix(2.2f, 1.2f, t)); };
            w.Rod(Finish::Steel, at(t0, -1.0f), at(t0, 1.0f), 0.14f);
            if (su > 0.0f && y < 4.0f)
            {
                // Open for the chute, knees in its corners
                for (const float sv : {-1.0f, 1.0f})
                {
                    w.Rod(Finish::Steel, at(t0 + (t1 - t0) * 0.6f, sv), glm::mix(at(t1, 0.0f), at(t1, sv), 0.45f), 0.1f);
                }
                continue;
            }
            w.Rod(Finish::Steel, at(t0, -1.0f), at(t1, 1.0f), 0.1f);
        }
    }
    for (float y = 6.6f; y < kHigh; y += 3.6f)
    {
        const float t = y / kHigh;
        for (const float sv : {-1.0f, 1.0f})
        {
            w.Rod(Finish::Steel, {u - glm::mix(2.2f, 1.5f, t), y, v + sv * glm::mix(2.2f, 1.2f, t)}, {u + glm::mix(2.2f, 1.5f, t), y, v + sv * glm::mix(2.2f, 1.2f, t)}, 0.14f);
        }
    }
    w.Box(Finish::Grate, {u - 2.2f, kHigh, v - 1.9f}, {u + 2.2f, kHigh + 0.14f, v + 1.9f});
    // To the near side of the winder's drum, in through the roof of its house
    const glm::vec2 sheave{v, kHigh + 1.95f};
    const glm::vec2 drum{house + 0.9f, 1.5f};
    constexpr float kSheave = 1.6f;
    constexpr float kDrum = 0.86f;
    const glm::vec2 toDrum = glm::normalize(drum - sheave);
    const float cross = (kSheave + kDrum) / glm::distance(drum, sheave);
    const glm::vec2 square = glm::vec2(-toDrum.y, toDrum.x) * std::sqrt(1.0f - cross * cross) + toDrum * cross;
    for (const float su : {-0.45f, 0.45f})
    {
        MeshData wheel = Lathe({{1.55f, -0.12f}, {1.7f, -0.12f}, {1.6f, 0.0f}, {1.7f, 0.12f}, {1.45f, 0.12f}, {1.45f, -0.12f}, {1.55f, -0.12f}}, glm::vec3(0.0f), 0.0f, 28);
        const glm::mat4 place = glm::translate(glm::mat4(1.0f), {u + su, kHigh + 1.95f, v}) * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        w.Mesh(Finish::Warning, wheel, place, false);
        for (int i = 0; i < 4; ++i)
        {
            const float a = kTau * static_cast<float>(i) / 8.0f + 0.2f;
            const glm::vec3 r{0.0f, std::cos(a) * 1.5f, std::sin(a) * 1.5f};
            w.Rod(Finish::DarkSteel, glm::vec3(u + su, kHigh + 1.95f, v) - r, glm::vec3(u + su, kHigh + 1.95f, v) + r, 0.08f);
        }
        w.Rod(Finish::DarkSteel, {u + su - 0.4f, kHigh + 1.95f, v}, {u + su + 0.4f, kHigh + 1.95f, v}, 0.26f);
        for (const float k : {-0.34f, 0.34f})
        {
            w.Beam(Finish::DarkSteel, {u + su + k, kHigh + 0.14f, v - 1.0f}, {u + su + k, kHigh + 1.95f, v}, 0.1f, 0.12f);
            w.Beam(Finish::DarkSteel, {u + su + k, kHigh + 0.14f, v + 1.0f}, {u + su + k, kHigh + 1.95f, v}, 0.1f, 0.12f);
        }
        // The rope, down the shaft and back to the drum
        std::vector<glm::vec3> rope{{u + su, 0.8f, v - kSheave}};
        const float last = std::atan2(square.y, square.x);
        for (int i = 0; i <= 16; ++i)
        {
            const float a = glm::mix(kTau * 0.5f, last, static_cast<float>(i) / 16.0f);
            rope.push_back({u + su, sheave.y + kSheave * std::sin(a), v + kSheave * std::cos(a)});
        }
        rope.push_back({u + su, drum.y - square.y * kDrum, drum.x - square.x * kDrum});
        w.Mesh(Finish::DarkSteel, Tube(rope, 0.026f, 0.0f, 8));
    }
    w.Beacon({u, kHigh + 0.14f, v - 1.6f});
    // Its mouth, a collar with a grille over
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {u - 1.9f, v - 1.9f}, {u + 1.9f, v - 1.9f}, 0.0f, 1.0f, 0.3f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {u - 1.9f, v + 1.9f}, {u + 1.9f, v + 1.9f}, 0.0f, 1.0f, 0.3f, {}, -1.0f);
    for (const float s : {-1.0f, 1.0f})
    {
        w.Wall(Finish::ConcreteDark, Finish::Concrete, {u + s * 1.75f, v - 1.75f}, {u + s * 1.75f, v + 1.75f}, 0.0f, 1.0f, 0.3f, {}, -s);
    }
    w.Box(Finish::Rubber, {u - 1.6f, 0.0f, v - 1.75f}, {u + 1.6f, 0.05f, v + 1.75f}, false);
    for (float k = -1.4f; k < 1.5f; k += 0.28f)
    {
        w.Rod(Finish::DarkSteel, {u + k, 0.92f, v - 1.75f}, {u + k, 0.92f, v + 1.75f}, 0.05f);
    }
    w.Bump({u - 1.7f, 0.86f, v - 1.75f}, {u + 1.7f, 0.96f, v + 1.75f});
    w.Prop("headframe_house", {u, 0.0f, house}, 180.0f);
    w.Roof(u - 4.7f, house - 3.7f, u + 4.7f, house + 3.7f, 5.2f);
    // What the winder's driver has in there, and two lamps over it
    const auto within = [&](const char* name, float x, float z, float turn) { w.Prop(name, {u - x, 0.12f, house - z}, 180.0f + turn); };
    within("console", -3.62f, 1.0f, -90.0f);
    within("workbench", -2.65f, 2.92f, 0.0f);
    within("rack_a", -3.78f, -2.4f, -90.0f);
    within("extinguisher", 3.1f, 3.35f, 0.0f);
    within("cable_reel", 4.02f, -2.7f, 90.0f);
    within("bin", 2.0f, -3.18f, 180.0f);
    within("noticeboard", -1.7f, -3.32f, 180.0f);
    for (const float x : {-2.7f, 2.6f})
    {
        w.Lamp({u - x, 4.3f, house - 0.9f}, {0.0f, -1.0f, 0.0f}, kFlood, 24.0f, 13.0f, 115.0f, 168.0f, true, 0.8f);
    }
    // What comes up is tipped down a chute, and a belt under a hood carries it up to a bin that vehicles fill from
    const float h = half - 7.0f;
    const glm::vec3 tail{u + 4.6f, 1.1f, v};
    const glm::vec3 head{h - 0.6f, 9.75f, v};
    const glm::vec3 along = glm::normalize(head - tail);
    const glm::vec3 lift{-along.y, along.x, 0.0f};
    const float belt = glm::distance(tail, head);
    const auto on = [&](float t, float over, float side) { return tail + along * (belt * t) + lift * over + glm::vec3(0.0f, 0.0f, side); };
    for (const float s : {-1.0f, 1.0f})
    {
        w.Beam(Finish::Steel, on(-0.02f, 0.0f, s * 0.62f), on(1.01f, 0.0f, s * 0.62f), 0.1f, 0.32f, true);
        for (int i = 0; i <= 6; ++i)
        {
            const float t = 0.12f + 0.86f * static_cast<float>(i) / 6.0f;
            w.Beam(Finish::DarkSteel, on(t, 0.14f, s * 0.62f), on(t, 1.0f, s * 0.62f), 0.07f, 0.07f);
        }
    }
    w.Beam(Finish::Panel, on(0.1f, 1.02f, 0.0f), on(1.0f, 1.02f, 0.0f), 1.5f, 0.06f);
    w.Beam(Finish::Rubber, on(0.0f, 0.19f, 0.0f), on(1.0f, 0.19f, 0.0f), 0.96f, 0.03f);
    w.Beam(Finish::Rubber, on(0.0f, -0.19f, 0.0f), on(1.0f, -0.19f, 0.0f), 0.96f, 0.03f);
    w.Rod(Finish::DarkSteel, on(0.0f, 0.0f, -0.55f), on(0.0f, 0.0f, 0.55f), 0.38f);
    w.Rod(Finish::DarkSteel, on(1.0f, 0.0f, -0.55f), on(1.0f, 0.0f, 0.55f), 0.38f);
    for (float t = 0.07f; t < 0.97f; t += 0.075f)
    {
        w.Rod(Finish::Steel, on(t, 0.12f, -0.57f), on(t, 0.12f, 0.57f), 0.1f);
    }
    for (const float t : {0.02f, 0.3f, 0.58f, 0.84f})
    {
        // Its legs, wider at the foot, tied across
        const glm::vec3 top = on(t, -0.12f, 0.0f);
        const float spread = 0.62f + top.y * 0.12f;
        for (const float s : {-1.0f, 1.0f})
        {
            w.Beam(Finish::Steel, {top.x, 0.0f, v + s * spread}, {top.x, top.y, v + s * 0.62f}, 0.16f, 0.16f, true);
            w.Box(Finish::ConcreteDark, {top.x - 0.3f, 0.0f, v + s * spread - 0.3f}, {top.x + 0.3f, 0.18f, v + s * spread + 0.3f}, false);
        }
        for (float y = 2.4f; y < top.y - 0.6f; y += 2.2f)
        {
            const float wide = glm::mix(spread, 0.62f, y / top.y);
            w.Rod(Finish::Steel, {top.x, y, v - wide}, {top.x, y, v + wide}, 0.09f);
            const float above = std::min(y + 2.2f, top.y - 0.2f);
            w.Rod(Finish::Steel, {top.x, y, v - wide}, {top.x, above, v + glm::mix(spread, 0.62f, above / top.y)}, 0.06f);
        }
    }
    // The chute onto its foot
    const glm::vec3 spill{u + 1.7f, 5.6f, v};
    const glm::vec3 mouth{tail.x + 0.7f, 2.45f, v};
    w.Beam(Finish::Rust, spill, mouth, 1.0f, 0.06f, true);
    // Its upper end on a beam across the tower
    const float across = 5.22f / kHigh;
    w.Rod(Finish::Steel, {u + glm::mix(2.2f, 1.5f, across), 5.22f, v - glm::mix(2.2f, 1.2f, across)}, {u + glm::mix(2.2f, 1.5f, across), 5.22f, v + glm::mix(2.2f, 1.2f, across)}, 0.16f);
    for (const float s : {-1.0f, 1.0f})
    {
        w.Beam(Finish::PanelDark, spill + glm::vec3(0.0f, 0.24f, s * 0.5f), mouth + glm::vec3(0.0f, 0.24f, s * 0.5f), 0.06f, 0.56f);
        w.Beam(Finish::Steel, {tail.x + 0.2f, 0.0f, v + s * 0.95f}, {tail.x + 0.2f, 2.75f, v + s * 0.56f}, 0.12f, 0.12f);
    }
    w.Mesh(Finish::PanelDark, Bin({{0.42f, 1.75f}, {0.62f, 2.5f}}, {tail.x + 1.05f, 0.0f, v}, 0.05f));
    // The bin on its four legs, wide enough between them to drive through
    constexpr float kBin = 2.2f;
    constexpr float kBrim = 8.8f;
    const glm::vec3 bin{h, 0.0f, v};
    w.Mesh(Finish::Shell, Bin({{0.45f, 4.3f}, {kBin, 6.1f}, {kBin, kBrim}}, bin, 0.08f), true);
    for (const float y : {6.1f, 7.45f, kBrim - 0.06f})
    {
        for (const float s : {-1.0f, 1.0f})
        {
            w.Box(Finish::Trim, {h - kBin - 0.1f, y - 0.09f, v + s * (kBin + 0.05f) - 0.05f}, {h + kBin + 0.1f, y + 0.09f, v + s * (kBin + 0.05f) + 0.05f}, false);
            w.Box(Finish::Trim, {h + s * (kBin + 0.05f) - 0.05f, y - 0.09f, v - kBin}, {h + s * (kBin + 0.05f) + 0.05f, y + 0.09f, v + kBin}, false);
        }
    }
    for (const float s : {-1.0f, 1.0f})
    {
        for (const float k : {-0.75f, 0.75f})
        {
            w.Box(Finish::Trim, {h + k - 0.04f, 6.19f, v + s * (kBin + 0.03f) - 0.04f}, {h + k + 0.04f, kBrim - 0.15f, v + s * (kBin + 0.03f) + 0.04f}, false);
            w.Box(Finish::Trim, {h + s * (kBin + 0.03f) - 0.04f, 6.19f, v + k - 0.04f}, {h + s * (kBin + 0.03f) + 0.04f, kBrim - 0.15f, v + k + 0.04f}, false);
        }
        for (const float k : {-1.0f, 1.0f})
        {
            const glm::vec3 leg{h + s * (kBin + 0.22f), 0.0f, v + k * (kBin + 0.22f)};
            w.Box(Finish::Steel, leg - glm::vec3(0.12f, 0.0f, 0.12f), leg + glm::vec3(0.12f, kBrim, 0.12f));
            w.Box(Finish::Warning, leg + glm::vec3(-0.14f, 0.3f, -0.14f), leg + glm::vec3(0.14f, 1.5f, 0.14f), false);
            w.Box(Finish::ConcreteDark, leg - glm::vec3(0.35f, 0.0f, 0.35f), leg + glm::vec3(0.35f, 0.3f, 0.35f));
        }
        // Tied down both sides, open at the ends
        const float side = h + s * (kBin + 0.22f);
        w.Box(Finish::Steel, {side - 0.09f, 4.2f, v - kBin - 0.1f}, {side + 0.09f, 4.4f, v + kBin + 0.1f}, false);
        w.Rod(Finish::Steel, {side, 0.6f, v - kBin - 0.15f}, {side, 4.25f, v + kBin + 0.15f}, 0.09f);
        w.Rod(Finish::Steel, {side + s * 0.1f, 0.6f, v + kBin + 0.15f}, {side + s * 0.1f, 4.25f, v - kBin - 0.15f}, 0.09f);
        w.Box(Finish::Steel, {h - kBin - 0.1f, 5.95f, v + s * (kBin + 0.22f) - 0.09f}, {h + kBin + 0.1f, 6.15f, v + s * (kBin + 0.22f) + 0.09f}, false);
        // What holds the head of the belt
        w.Beam(Finish::Steel, {h - kBin, kBrim, v + s * 0.75f}, {head.x, head.y - 0.1f, v + s * 0.75f}, 0.1f, 0.14f);
        w.Beam(Finish::Steel, {h + 0.6f, kBrim, v + s * 0.75f}, {head.x, head.y - 0.1f, v + s * 0.75f}, 0.1f, 0.14f);
        w.Beam(Finish::Steel, {h - kBin, kBrim, v + s * 0.75f}, {h + kBin, kBrim, v + s * 0.75f}, 0.1f, 0.14f);
        w.Rod(Finish::DarkSteel, {head.x, head.y, v + s * 0.55f}, {head.x, head.y, v + s * 0.86f}, 0.2f);
    }
    // Its motor, and its hood over the drop
    w.Box(Finish::Blue, {head.x - 0.35f, head.y - 0.25f, v + 0.86f}, {head.x + 0.35f, head.y + 0.25f, v + 1.5f}, false);
    w.Box(Finish::PanelDark, {head.x + 0.42f, head.y - 0.75f, v - 0.7f}, {head.x + 0.48f, head.y + 1.0f, v + 0.7f}, false);
    // What is in it, and the gate it falls through
    w.Box(Finish::Rock, {h - kBin + 0.08f, 7.4f, v - kBin + 0.08f}, {h + kBin - 0.08f, 7.8f, v + kBin - 0.08f}, false);
    w.Mesh(Finish::Rock, Lathe({{2.1f, 7.78f}, {1.3f, 8.2f}, {0.5f, 8.7f}, {0.01f, 8.8f}}, bin, 0.0f, 11));
    w.Box(Finish::DarkSteel, {h - 0.55f, 3.95f, v - 0.55f}, {h + 0.55f, 4.32f, v + 0.55f}, false);
    w.Rod(Finish::Steel, {h + 0.55f, 4.13f, v}, {h + 1.5f, 4.13f, v}, 0.09f);
    w.Rod(Finish::Warning, {h + 1.1f, 4.13f, v}, {h + 2.36f, 4.13f, v}, 0.17f);
    w.Lamp({h - 1.4f, 4.6f, v}, {0.0f, -1.0f, 0.0f}, kWarm, 26.0f, 12.0f, 110.0f, 165.0f, true, 0.7f);
    w.Vehicle("hauler", {h, 0.0f, v}, 0.0f);
    // The heap of what was no good
    w.Mesh(Finish::Rock, Lathe({{5.0f, 0.0f}, {3.4f, 1.3f}, {1.7f, 2.7f}, {0.5f, 3.3f}, {0.01f, 3.35f}}, {h, 0.0f, size.deep - 5.6f}, 0.0f, 13), true);
    w.Post({-half + 1.0f, 0.0f, 2.0f}, {1.4f, 0.0f, 1.0f}, 7.0f, kSodium, 48.0f, 22.0f);
    w.Post({half - 0.8f, 0.0f, 2.6f}, {-1.4f, 0.0f, 1.0f}, 7.0f, kSodium, 48.0f, 22.0f);
}

void Terrace(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    constexpr float kHigh = 1.62f;
    w.Floor(Ground::Plaza, -half, 0.0f, half, size.deep);
    // Raised, steps up the front of it and a ramp at one end
    const float v0 = 4.6f;
    const float ramp = half - 2.4f;
    w.Box(Finish::Concrete, {-half + 0.5f, 0.0f, v0}, {ramp - 0.02f, kHigh, size.deep - 0.5f});
    w.Box(Finish::Trim, {-half + 0.48f, kHigh - 0.2f, v0 - 0.02f}, {-2.42f, kHigh - 0.06f, v0 + 0.04f}, false);
    w.Box(Finish::Trim, {2.42f, kHigh - 0.2f, v0 - 0.02f}, {ramp - 0.04f, kHigh - 0.06f, v0 + 0.04f}, false);
    constexpr int kSteps = 9;
    for (int i = 0; i < kSteps; ++i)
    {
        const float a = v0 - 0.3f * static_cast<float>(kSteps - i);
        w.Box(Finish::ConcreteDark, {-2.4f, 0.0f, a}, {2.4f, 0.18f * static_cast<float>(i + 1) - (i + 1 == kSteps ? 0.004f : 0.0f), i + 1 == kSteps ? v0 : a + 0.3f});
    }
    const float run = size.deep - 0.5f - v0 - 1.4f;
    w.Turned(Finish::ConcreteDark, {ramp + 0.88f, kHigh * 0.5f - 0.1f, v0 + run * 0.5f}, {1.76f, 0.2f, std::sqrt(run * run + kHigh * kHigh)}, {-std::atan2(kHigh, run) * 57.29578f, 0.0f, 0.0f});
    w.Box(Finish::Concrete, {ramp, 0.0f, v0 + run}, {ramp + 1.76f, kHigh - 0.003f, size.deep - 0.5f});
    w.Rail({ramp + 1.72f, 0.0f, v0}, {ramp + 1.72f, kHigh, v0 + run});
    w.Rail({ramp + 1.72f, kHigh, v0 + run}, {ramp + 1.72f, kHigh, size.deep - 0.55f});
    w.Rail({ramp - 0.1f, kHigh, v0 + 0.1f}, {ramp - 0.1f, kHigh, v0 + run});
    w.Rail({-half + 0.6f, kHigh, v0 + 0.1f}, {-2.45f, kHigh, v0 + 0.1f});
    w.Rail({2.45f, kHigh, v0 + 0.1f}, {ramp - 0.1f, kHigh, v0 + 0.1f});
    w.Rail({-half + 0.6f, kHigh, v0 + 0.1f}, {-half + 0.6f, kHigh, size.deep - 0.6f});
    w.Rail({-half + 0.6f, kHigh, size.deep - 0.6f}, {ramp + 1.72f, kHigh, size.deep - 0.6f});
    // On it, a roof on trees of steel, seats, and glasses to look out through
    for (const float u : {-5.0f, 3.0f})
    {
        const float mid = (v0 + size.deep) * 0.5f + 0.6f;
        w.Round(Finish::DarkSteel, {u, kHigh, mid}, 0.3f, 3.0f);
        for (int i = 0; i < 4; ++i)
        {
            const float a = kTau * (static_cast<float>(i) + 0.5f) / 4.0f;
            w.Rod(Finish::DarkSteel, {u, kHigh + 2.4f, mid}, {u + 2.4f * std::cos(a), kHigh + 3.7f, mid + 2.4f * std::sin(a)}, 0.12f);
        }
        w.Box(Finish::Roofing, {u - 3.2f, kHigh + 3.7f, mid - 3.2f}, {u + 3.2f, kHigh + 3.82f, mid + 3.2f});
        w.Box(Finish::Trim, {u - 3.25f, kHigh + 3.66f, mid - 3.25f}, {u + 3.25f, kHigh + 3.76f, mid - 3.15f}, false);
        w.Box(Finish::Trim, {u - 3.25f, kHigh + 3.66f, mid + 3.15f}, {u + 3.25f, kHigh + 3.76f, mid + 3.25f}, false);
        w.Lamp({u, kHigh + 3.5f, mid + 0.7f}, {0.0f, -1.0f, 0.0f}, kWarm, 18.0f, 11.0f, 110.0f, 165.0f, true, 0.12f);
        w.Roof(u - 3.2f, mid - 3.2f, u + 3.2f, mid + 3.2f, kHigh + 3.7f, true);
        Works up = w;
        up.base += kHigh;
        up.Prop("table", {u + 1.6f, 0.0f, mid + 0.6f}, random.Range(-15.0f, 15.0f));
        Seat(up, u - 1.8f, mid, 90.0f);
    }
    for (const float u : {-half + 2.0f, half - 5.0f})
    {
        w.Prop("viewer", {u, kHigh, size.deep - 1.15f});
    }
    Bed(w, {-half + 0.4f, 0.8f, -3.4f, 3.4f}, false);
    Bed(w, {3.4f, 0.8f, half - 3.0f, 3.4f}, false);
}

void Cooling(Works& w, const Size& size)
{
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    for (const float s : {-1.0f, 1.0f})
    {
        const glm::vec3 mid{s * (half * 0.5f), 0.0f, size.deep * 0.5f};
        // Waisted, standing on legs all round, to be walked in under
        constexpr float kFoot = 7.6f;
        constexpr float kOff = 3.0f;
        std::vector<glm::vec2> outline;
        for (int i = 0; i <= 10; ++i)
        {
            const float t = static_cast<float>(i) / 10.0f;
            const float x = (t - 0.72f) / 0.72f;
            outline.push_back({4.5f * std::sqrt(1.0f + 1.7f * x * x), kOff + 18.0f * t});
        }
        w.Mesh(Finish::Concrete, Lathe(outline, mid, 0.28f, 32), true);
        w.Mesh(Finish::Trim, Lathe({{outline.back().x + 0.02f, kOff + 17.4f}, {outline.back().x + 0.16f, kOff + 17.5f}, {outline.back().x + 0.16f, kOff + 18.1f}, {outline.back().x - 0.34f, kOff + 18.1f}}, mid, 0.05f, 32));
        constexpr int kLegs = 14;
        for (int i = 0; i < kLegs; ++i)
        {
            const float a = kTau * static_cast<float>(i) / static_cast<float>(kLegs);
            const float b = kTau * (static_cast<float>(i) + 0.5f) / static_cast<float>(kLegs);
            const float c = kTau * (static_cast<float>(i) + 1.0f) / static_cast<float>(kLegs);
            const glm::vec3 top = mid + glm::vec3(std::sin(b) * (outline[0].x - 0.14f), kOff + 0.1f, std::cos(b) * (outline[0].x - 0.14f));
            w.Rod(Finish::ConcreteDark, mid + glm::vec3(std::sin(a) * kFoot, 0.0f, std::cos(a) * kFoot), top, 0.34f, true);
            w.Rod(Finish::ConcreteDark, mid + glm::vec3(std::sin(c) * kFoot, 0.0f, std::cos(c) * kFoot), top, 0.34f, true);
        }
        // Inside, its pipe and the sprays off it, over a basin
        w.Round(Finish::Steel, mid, 0.9f, 5.0f);
        for (int i = 0; i < 6; ++i)
        {
            const float a = kTau * static_cast<float>(i) / 6.0f;
            w.Rod(Finish::Steel, mid + glm::vec3(0.0f, 4.7f, 0.0f), mid + glm::vec3(std::sin(a) * 6.0f, 4.7f, std::cos(a) * 6.0f), 0.2f);
            for (const float r : {2.4f, 4.6f})
            {
                w.Round(Finish::DarkSteel, mid + glm::vec3(std::sin(a) * r, 4.35f, std::cos(a) * r), 0.16f, 0.3f, false);
            }
        }
        w.Mesh(Finish::ConcreteDark, Lathe({{3.4f, 0.0f}, {3.4f, 0.5f}}, mid, 0.25f, 24), true);
        w.Mesh(Finish::GlassDark, Lathe({{3.2f, 0.0f}, {3.2f, 0.34f}}, mid, 0.0f, 24), true);
        w.Steam(mid + glm::vec3(0.0f, kOff + 17.0f, 0.0f), 1.0f);
        w.Lamp(mid + glm::vec3(1.6f, 4.2f, 1.6f), {0.0f, -1.0f, 0.0f}, kFlood, 26.0f, 12.0f, 110.0f, 160.0f);
        w.Rod(Finish::DarkSteel, mid + glm::vec3(1.6f, 4.3f, 1.6f), mid + glm::vec3(1.6f, 4.7f, 1.6f), 0.05f);
        w.Rod(Finish::DarkSteel, mid + glm::vec3(1.6f, 4.7f, 1.6f), mid + glm::vec3(0.0f, 4.7f, 0.0f), 0.07f);
        w.Beacon(mid + glm::vec3(0.0f, kOff + 18.1f, outline.back().x - 0.1f));
    }
    // Pipes between them, along the back
    const float back = size.deep - 1.4f;
    w.Pipe(Finish::Steel, {{-half * 0.5f, 0.6f, size.deep * 0.5f}, {-half * 0.5f, 0.6f, back}, {half * 0.5f, 0.6f, back}, {half * 0.5f, 0.6f, size.deep * 0.5f}}, 0.6f, 1.1f, true);
    for (const float s : {-1.0f, 1.0f})
    {
        w.Flange({s * (half * 0.5f - 1.9f), 0.6f, back}, {1.0f, 0.0f, 0.0f}, 0.6f);
        w.Flange({s * half * 0.5f, 0.6f, back - 1.9f}, {0.0f, 0.0f, 1.0f}, 0.6f);
        w.Box(Finish::ConcreteDark, {s * 3.0f - 0.3f, 0.0f, back - 0.4f}, {s * 3.0f + 0.3f, 0.36f, back + 0.4f});
    }
    w.Prop("pump", {0.0f, 0.0f, back - 2.0f}, 0.0f);
}

void Silos(Works& w, const Size& size)
{
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    const float v = 9.0f;
    constexpr float kHigh = 15.0f;
    constexpr float kRadius = 2.9f;
    for (int i = 0; i < 3; ++i)
    {
        const float u = -half + 5.4f + 7.0f * static_cast<float>(i);
        // On a skirt with a way in under the cone
        w.Mesh(Finish::Panel, Lathe({{kRadius, 0.0f}, {kRadius, 3.0f}}, {u, 0.0f, v}, 0.1f, 20, 210.0f, 510.0f), true);
        w.Mesh(Finish::Panel, Lathe({{0.45f, 2.3f}, {kRadius, 4.6f}, {kRadius, kHigh}, {0.5f, kHigh + 1.3f}}, {u, 0.0f, v}, 0.0f, 24), true);
        w.Mesh(Finish::Panel, Lathe({{kRadius, 3.0f}, {kRadius, 4.6f}}, {u, 0.0f, v}, 0.1f, 24), true);
        for (float y = 4.6f; y < kHigh; y += 2.6f)
        {
            w.Mesh(Finish::Trim, Lathe({{kRadius + 0.01f, y - 0.09f}, {kRadius + 0.08f, y - 0.06f}, {kRadius + 0.08f, y + 0.06f}, {kRadius + 0.01f, y + 0.09f}, {kRadius + 0.01f, y - 0.09f}}, {u, 0.0f, v}, 0.0f, 24));
        }
        w.Mesh(Finish::DarkSteel, Lathe({{0.0f, 1.62f}, {0.3f, 1.62f}, {0.3f, 1.68f}, {0.22f, 1.7f}, {0.22f, 1.95f}, {0.44f, 2.2f}, {0.58f, 2.2f}, {0.58f, 2.3f}, {0.45f, 2.31f}}, {u, 0.0f, v}, 0.0f, 24));
        w.Rod(Finish::Steel, {u - 0.4f, 1.8f, v}, {u - 0.2f, 1.8f, v}, 0.05f);
        w.Rod(Finish::Red, {u - 0.4f, 1.66f, v}, {u - 0.4f, 1.94f, v}, 0.03f);
        w.WallLamp({u, 3.1f, v - kRadius - 0.5f}, {u, 0.0f, v - kRadius}, {0.0f, -1.0f, 0.12f}, kWarm, 12.0f, 9.0f, 110.0f, 160.0f);
    }
    // A walk over their tops from a stair tower beside them
    const float top = kHigh + 1.5f;
    const float from = -half + 5.4f;
    const float to = half - 6.0f;
    w.Box(Finish::Grate, {from - 1.2f, top, v - 0.7f}, {to, top + 0.1f, v + 0.7f});
    w.Rail({from - 1.15f, top + 0.1f, v - 0.66f}, {to - 0.05f, top + 0.1f, v - 0.66f});
    w.Rail({from - 1.15f, top + 0.1f, v + 0.66f}, {to - 0.05f, top + 0.1f, v + 0.66f});
    w.Rail({from - 1.15f, top + 0.1f, v - 0.66f}, {from - 1.15f, top + 0.1f, v + 0.66f});
    for (int i = 0; i < 3; ++i)
    {
        const float u = -half + 5.4f + 7.0f * static_cast<float>(i);
        w.Round(Finish::DarkSteel, {u, kHigh + 1.28f, v}, 1.0f, 0.24f, false);
    }
    // Its stairs, back and forth
    constexpr float kFlight = 1.05f;
    const float s0 = to + 0.05f;
    const int flights = 7;
    const float rise = (top + 0.1f) / static_cast<float>(flights);
    const float run = 0.28f * std::ceil(rise / 0.18f);
    const float a = v + 0.7f - 1.2f;
    for (int f = 0; f < flights; ++f)
    {
        const bool out = f % 2 == 1; // away to the front, or back
        const float u = s0 + kFlight * (out ? 1.65f : 0.55f) + 0.06f;
        const float low = rise * static_cast<float>(f);
        w.Stair(u, out ? a : a - run, kFlight, low, low + rise, true, out ? -1.0f : 1.0f);
        const float land = low + rise;
        if (out)
        {
            w.Box(Finish::Grate, {s0, land - 0.1f, a - run - 1.15f}, {s0 + 2.0f * kFlight + 0.3f, land - 0.004f, a - run});
            w.Rail({s0 + 0.05f, land, a - run - 1.1f}, {s0 + 2.0f * kFlight + 0.25f, land, a - run - 1.1f});
            for (const float side : {s0 + 0.05f, s0 + 2.0f * kFlight + 0.25f})
            {
                w.Rail({side, land, a - run - 1.1f}, {side, land, a - run - 0.05f});
            }
        }
        else
        {
            w.Box(Finish::Grate, {s0, land - 0.1f, a}, {s0 + 2.0f * kFlight + 0.3f, land - 0.004f, a + 1.2f});
            w.Rail({s0 + 0.05f, land, a + 1.16f}, {s0 + 2.0f * kFlight + 0.25f, land, a + 1.16f});
            w.Rail({s0 + 2.0f * kFlight + 0.25f, land, a + 0.05f}, {s0 + 2.0f * kFlight + 0.25f, land, a + 1.16f});
            if (f + 1 < flights)
            {
                w.Rail({s0 + 0.05f, land, a + 0.05f}, {s0 + 0.05f, land, a + 1.16f});
            }
            else
            {
                // No more stairs from here
                w.Rail({s0 + kFlight + 0.25f, land, a + 0.05f}, {s0 + 2.0f * kFlight + 0.25f, land, a + 0.05f});
            }
        }
    }
    for (const float pu : {s0 + 0.02f, s0 + 2.0f * kFlight + 0.3f})
    {
        for (const float pv : {a - run - 1.1f, a + 1.2f})
        {
            w.Box(Finish::Steel, {pu - 0.08f, 0.0f, pv - 0.08f}, {pu + 0.08f, top + 1.15f, pv + 0.08f});
        }
    }
    w.Beacon({s0 + kFlight, top + 0.1f, a + 0.95f});
    w.Vehicle("hauler", {-half + 9.0f, 0.0f, 2.6f}, 90.0f);
    w.Post({-half + 0.8f, 0.0f, 2.0f}, {1.4f, 0.0f, 1.0f}, 6.5f, kSodium, 42.0f, 20.0f);
}

void Court(Works& w, const Size& size)
{
    const float half = size.wide * 0.5f;
    const float in = 7.0f;
    const float v0 = 3.0f;
    const float v1 = size.deep - 3.0f;
    const float mid = (v0 + v1) * 0.5f;
    // Its lines
    const auto line = [&](float a0, float b0, float a1, float b1) { w.Floor(Ground::White, a0, b0, a1, b1); };
    constexpr float kLine = 0.08f;
    line(-in, v0, in, v0 + kLine);
    line(-in, v1 - kLine, in, v1);
    line(-in, v0 + kLine, -in + kLine, v1 - kLine);
    line(in - kLine, v0 + kLine, in, v1 - kLine);
    line(-in + kLine, mid - kLine * 0.5f, in - kLine, mid + kLine * 0.5f);
    w.kit.ground.Ring(Ground::White, w.Ground(0.0f, mid), 1.8f, kLine, 28);
    for (const float s : {-1.0f, 1.0f})
    {
        const float end = s < 0.0f ? v0 : v1;
        const float out = end - s * 5.6f;
        line(-2.2f, std::min(end, out), -2.2f + kLine, std::max(end, out));
        line(2.2f - kLine, std::min(end, out), 2.2f, std::max(end, out));
        line(-2.2f, out - kLine * 0.5f, 2.2f, out + kLine * 0.5f);
        // A hoop at each end
        const float post = end + s * 0.9f;
        w.Box(Finish::DarkSteel, {-0.1f, 0.0f, post - 0.1f}, {0.1f, 3.3f, post + 0.1f});
        w.Beam(Finish::DarkSteel, {0.0f, 3.25f, post}, {0.0f, 3.3f, end - s * 0.6f}, 0.1f, 0.12f);
        w.Box(Finish::White, {-0.9f, 2.9f, std::min(end - s * 0.6f, end - s * 0.66f)}, {0.9f, 3.95f, std::max(end - s * 0.6f, end - s * 0.66f)});
        w.Box(Finish::Orange, {-0.3f, 3.05f, std::min(end - s * 0.655f, end - s * 0.675f)}, {0.3f, 3.45f, std::max(end - s * 0.655f, end - s * 0.675f)}, false);
        w.Mesh(Finish::Orange, Lathe({{0.23f, 3.04f}, {0.25f, 3.05f}, {0.23f, 3.06f}, {0.23f, 3.04f}}, {0.0f, 0.0f, end - s * 0.94f}, 0.0f, 18));
        Seat(w, s * (half - 1.0f), mid - 4.0f, s > 0.0f ? 90.0f : -90.0f);
        Seat(w, s * (half - 1.0f), mid + 4.0f, s > 0.0f ? 90.0f : -90.0f);
        w.Post({s * (half - 0.4f), 0.0f, mid}, {-s * 1.8f, 0.0f, 0.0f}, 7.0f, kFlood, 55.0f, 22.0f);
    }
    w.Floor(Ground::Dark, -half, 0.0f, half, size.deep);
}

void Slipway(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    // A ship half built: her frames up, some of her plates on
    constexpr float kRadius = 4.6f;
    constexpr float kKeel = 1.3f;
    constexpr float kApart = 3.2f;
    const float from = 7.0f;
    const int frames = 11;
    const glm::vec3 primer{0.44f, 0.20f, 0.13f};
    const glm::vec3 steel{0.36f, 0.37f, 0.36f};
    const auto beam = [&](int i)
    {
        // Narrowing to the bow, at the front
        const float t = static_cast<float>(i) / static_cast<float>(frames - 1);
        return kRadius * (0.45f + 0.55f * std::sqrt(std::min(1.0f, t * 1.6f)));
    };
    const auto arc = [&](float r, float a0, float a1, int pieces)
    {
        std::vector<glm::vec2> line;
        for (int k = 0; k <= pieces; ++k)
        {
            const float a = glm::radians(glm::mix(a0, a1, static_cast<float>(k) / static_cast<float>(pieces)));
            line.push_back({r * std::cos(a), kKeel + kRadius + r * 0.86f * std::sin(a)});
        }
        return line;
    };
    for (int i = 0; i < frames; ++i)
    {
        const float v = from + kApart * static_cast<float>(i);
        const float r = beam(i);
        w.Mesh(Finish::Rust, Shell(arc(r - 0.32f, 270.0f, -90.0f, 24), v - 0.09f, v + 0.09f, 0.3f), true);
        // A deck beam across it
        w.Box(Finish::Rust, {-r * 0.9f, kKeel + kRadius - 1.55f, v - 0.08f}, {r * 0.9f, kKeel + kRadius - 1.3f, v + 0.08f});
        // Shored up
        for (const float s : {-1.0f, 1.0f})
        {
            if (i % 2 == 0)
            {
                w.Rod(Finish::Wood, {s * (r + 1.6f), 0.0f, v}, {s * r * 0.84f, kKeel + kRadius - r * 0.42f, v}, 0.26f, true);
            }
        }
        const float keel = kKeel + kRadius - r * 0.86f;
        w.Box(Finish::Wood, {-0.6f, 0.0f, v - 0.3f}, {0.6f, keel - 0.02f, v + 0.3f});
    }
    const float last = from + kApart * static_cast<float>(frames - 1);
    // Plates, more of them aft
    for (int i = 0; i + 1 < frames; ++i)
    {
        const float r = std::min(beam(i), beam(i + 1));
        const float v = from + kApart * static_cast<float>(i);
        for (int k = 0; k < 9; ++k)
        {
            const float a0 = 270.0f - 40.0f * static_cast<float>(k);
            const bool top = k == 4 || (k == 3 && i > 3) || (k == 5 && i > 3);
            if (top || !random.Chance(0.25f + 0.07f * static_cast<float>(i)) || (i == 3 && (k == 0 || k == 8)))
            {
                continue;
            }
            const MeshData plate = Shell(arc(r + 0.02f, a0, a0 - 39.4f, 4), v + 0.03f, v + kApart - 0.03f, 0.06f);
            const bool painted = random.Chance(0.35f);
            w.Mesh(Finish::Steel, plate, glm::mat4(1.0f), true, painted ? &primer : &steel);
        }
    }
    // Her deck, laid from the stern as far as it goes, and a stair up to it
    const float deck = kKeel + kRadius - 1.3f;
    const float inner = beam(5) * 0.86f;
    w.Box(Finish::Grate, {-inner, deck, from + kApart * 4.0f}, {inner, deck + 0.08f, last + 0.4f});
    const int steps = static_cast<int>(std::ceil((deck + 0.08f) / 0.18f));
    w.Stair(0.0f, last + 0.4f + 0.28f * static_cast<float>(steps), 1.4f, 0.0f, deck + 0.08f, true, -1.0f);
    w.Rail({-inner + 0.05f, deck + 0.08f, last + 0.35f}, {-0.8f, deck + 0.08f, last + 0.35f});
    w.Rail({0.8f, deck + 0.08f, last + 0.35f}, {inner - 0.05f, deck + 0.08f, last + 0.35f});
    // Staging along her sides
    for (const float s : {-1.0f, 1.0f})
    {
        const float u0 = s * (kRadius + 1.9f);
        const float u1 = s * (kRadius + 3.3f);
        const float lo = std::min(u0, u1);
        const float hi = std::max(u0, u1);
        const float v0 = from + 9.0f;
        const float v1 = last - 1.0f;
        for (float v = v0; v <= v1 + 0.01f; v += (v1 - v0) / 7.0f)
        {
            for (const float u : {lo, hi})
            {
                w.Round(Finish::Steel, {u, 0.0f, v}, 0.07f, 7.4f);
            }
            w.Rod(Finish::Steel, {lo, 2.95f, v}, {hi, 2.95f, v}, 0.05f);
            w.Rod(Finish::Steel, {lo, 5.95f, v}, {hi, 5.95f, v}, 0.05f);
        }
        for (const float y : {3.0f, 6.0f})
        {
            w.Box(Finish::Wood, {lo + 0.05f, y, v0 - 0.4f}, {hi - 0.05f, y + 0.06f, v1 + 0.4f});
            w.Rod(Finish::Steel, {s > 0.0f ? hi : lo, y + 1.0f, v0}, {s > 0.0f ? hi : lo, y + 1.0f, v1}, 0.05f);
            w.Rod(Finish::Steel, {s > 0.0f ? hi : lo, y + 0.5f, v0}, {s > 0.0f ? hi : lo, y + 0.5f, v1}, 0.05f);
        }
        for (float v = v0; v < v1 - 1.0f; v += (v1 - v0) / 7.0f * 2.0f)
        {
            w.Rod(Finish::Steel, {s > 0.0f ? hi : lo, 0.1f, v}, {s > 0.0f ? hi : lo, 2.95f, v + (v1 - v0) / 7.0f}, 0.05f);
        }
        w.Post({s * (half - 0.5f), 0.0f, 4.0f}, {-s * 1.8f, 0.0f, 1.0f}, 9.0f, kFlood, 80.0f, 28.0f);
        w.Lamp({s * 1.5f, deck - 0.4f, from + kApart * 7.5f}, {0.0f, -1.0f, 0.0f}, kWarm, 12.0f, 9.0f, 110.0f, 160.0f, true, 0.32f);
    }
    w.Prop("pad_gas_rack", {-half + 1.6f, 0.0f, 12.0f}, -90.0f);
    w.Prop("workbench", {half - 1.4f, 0.0f, 9.0f}, 90.0f);
    w.Prop("pad_tool_chest", {half - 1.2f, 0.0f, 12.0f}, 90.0f);
    w.Pallets({-half + 1.6f, 0.0f, 8.0f}, 2);
    for (int i = 0; i < 5; ++i)
    {
        w.Box(Finish::Steel, {-half + 1.0f + 0.03f * static_cast<float>(i % 2), 0.05f + 0.07f * static_cast<float>(i), 16.0f}, {-half + 3.0f + 0.03f * static_cast<float>(i % 2), 0.11f + 0.07f * static_cast<float>(i), 20.0f}, i == 4);
    }
    w.Box(Finish::Wood, {-half + 1.2f, 0.0f, 16.6f}, {-half + 2.8f, 0.05f, 16.8f}, false);
    w.Box(Finish::Wood, {-half + 1.2f, 0.0f, 19.2f}, {-half + 2.8f, 0.05f, 19.4f}, false);
}

void Growhouses(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    const bool dead = w.kit.style.abandoned;
    w.Floor(Ground::Yard, -half, 0.0f, half, size.deep);
    constexpr float kHalf = 3.6f;
    const float v0 = 3.0f;
    const float v1 = size.deep - 1.5f;
    for (int g = 0; g < 3; ++g)
    {
        const float mid = -half + 5.0f + 10.0f * static_cast<float>(g);
        // Glass on white frames, pitched
        constexpr float kEave = 2.3f;
        constexpr float kRidge = 3.9f;
        for (const float s : {-1.0f, 1.0f})
        {
            w.Box(Finish::Concrete, {mid + s * kHalf - 0.1f, 0.0f, v0}, {mid + s * kHalf + 0.1f, 0.4f, v1});
            w.Box(Finish::Glass, {mid + s * kHalf - 0.015f, 0.4f, v0 + 0.05f}, {mid + s * kHalf + 0.015f, kEave, v1 - 0.05f}, false);
            w.Bump({mid + s * kHalf - 0.04f, 0.4f, v0}, {mid + s * kHalf + 0.04f, kEave, v1});
            w.Box(Finish::White, {mid + s * kHalf - 0.06f, kEave - 0.05f, v0 - 0.06f}, {mid + s * kHalf + 0.06f, kEave + 0.06f, v1 + 0.06f}, false);
        }
        w.Mesh(Finish::Glass, Shell({{mid - kHalf, kEave + 0.05f}, {mid, kRidge}, {mid + kHalf, kEave + 0.05f}}, v0 + 0.03f, v1 - 0.03f, 0.03f), true);
        w.Box(Finish::White, {mid - 0.07f, kRidge - 0.05f, v0 - 0.06f}, {mid + 0.07f, kRidge + 0.09f, v1 + 0.06f}, false);
        const int bays = static_cast<int>(std::round((v1 - v0) / 2.2f));
        for (int i = 0; i <= bays; ++i)
        {
            const float v = glm::mix(v0, v1, static_cast<float>(i) / static_cast<float>(bays));
            for (const float s : {-1.0f, 1.0f})
            {
                w.Box(Finish::White, {mid + s * kHalf - 0.045f, 0.4f, v - 0.045f}, {mid + s * kHalf + 0.045f, kEave - 0.05f, v + 0.045f}, false);
                w.Beam(Finish::White, {mid + s * kHalf, kEave + 0.03f, v}, {mid, kRidge + 0.02f, v}, 0.08f, 0.14f);
            }
            if (i % 2 == 0)
            {
                w.Rod(Finish::White, {mid - kHalf, kEave, v}, {mid + kHalf, kEave, v}, 0.05f);
            }
        }
        // Its ends, a door in the front of it
        for (const float v : {v0, v1})
        {
            for (const float s : {-1.0f, 1.0f})
            {
                const float a = v == v0 ? 0.6f : 0.02f;
                const float lo = std::min(mid + s * a, mid + s * (kHalf - 0.1f));
                const float hi = std::max(mid + s * a, mid + s * (kHalf - 0.1f));
                w.Box(Finish::Concrete, {lo, 0.0f, v - 0.08f}, {hi, 0.4f, v + 0.08f});
                w.Box(Finish::Glass, {lo, 0.4f, v - 0.012f}, {hi, kEave - 0.05f, v + 0.012f}, false);
                w.Bump({lo, 0.4f, v - 0.04f}, {hi, kEave, v + 0.04f});
                if (v == v0 || s > 0.0f)
                {
                    const float post = v == v0 ? mid + s * a : mid;
                    w.Box(Finish::White, {post - 0.05f, 0.0f, v - 0.09f}, {post + 0.05f, kEave - 0.05f, v + 0.09f}, false);
                }
            }
            w.Box(Finish::White, {mid - kHalf + 0.06f, kEave - 0.05f, v - 0.05f}, {mid + kHalf - 0.06f, kEave + 0.05f, v + 0.05f}, false);
            w.Mesh(Finish::Glass, OutpostHalls::Gable({{mid - kHalf, kEave + 0.07f}, {mid, kRidge}, {mid + kHalf, kEave + 0.07f}}, kEave + 0.05f, v - 0.01f, v + 0.01f));
        }
        // Benches down both sides of it, planted
        for (const float s : {-1.0f, 1.0f})
        {
            const float lo = mid + (s < 0.0f ? -kHalf + 0.35f : 1.0f);
            const float hi = mid + (s < 0.0f ? -1.0f : kHalf - 0.35f);
            w.Box(Finish::Steel, {lo, 0.72f, v0 + 0.9f}, {hi, 0.94f, v1 - 0.7f});
            w.Box(Finish::Soil, {lo + 0.08f, 0.94f, v0 + 0.98f}, {hi - 0.08f, 0.965f, v1 - 0.78f}, false);
            for (float v = v0 + 1.4f; v < v1 - 0.8f; v += 3.0f)
            {
                for (const float u : {lo + 0.12f, hi - 0.12f})
                {
                    w.Box(Finish::DarkSteel, {u - 0.04f, 0.0f, v - 0.04f}, {u + 0.04f, 0.72f, v + 0.04f}, false);
                }
            }
            for (float v = v0 + 1.6f; v < v1 - 1.0f; v += 0.85f)
            {
                for (const float u : {glm::mix(lo, hi, 0.28f), glm::mix(lo, hi, 0.72f)})
                {
                    if (!dead || random.Chance(0.2f))
                    {
                        w.Grow(g == 1 ? "shrub" : "grass", {u, 0.95f, v}, g == 1 ? random.Range(0.55f, 0.8f) : random.Range(0.4f, 0.6f));
                    }
                }
            }
            // Lamps over them, pink for growing by
            w.Box(Finish::White, {(lo + hi) * 0.5f - 0.1f, 2.05f, v0 + 1.4f}, {(lo + hi) * 0.5f + 0.1f, 2.12f, v1 - 1.2f}, false);
            const float under = glm::mix(kRidge, kEave + 0.05f, std::abs((lo + hi) * 0.5f - mid) / kHalf);
            for (float v = v0 + 2.0f; v < v1 - 1.2f; v += 3.6f)
            {
                w.Rod(Finish::White, {(lo + hi) * 0.5f, 2.11f, v}, {(lo + hi) * 0.5f, under + 0.01f, v}, 0.025f);
            }
        }
        w.Lamp({mid, 2.75f, (v0 + v1) * 0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.62f, 0.92f}, 16.0f, 11.0f, 120.0f, 170.0f);
        w.Rod(Finish::White, {mid, 2.85f, (v0 + v1) * 0.5f}, {mid, kRidge, (v0 + v1) * 0.5f}, 0.03f);
        w.Roof(mid - kHalf, v0, mid + kHalf, v1, 3.0f);
    }
    w.Drums({half - 1.6f, 0.0f, 1.0f}, 3);
    w.Prop("sacks", {-half + 0.8f, 0.0f, 1.4f}, 20.0f);
}

// A rig over a hole a long way down, those who work it living beside it
void Drill(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Gravel, -half, 0.0f, half, size.deep);
    const float u = -6.0f;
    const float v = 15.0f;
    constexpr float kDeck = 2.52f;
    constexpr float kSide = 3.4f;
    constexpr float kHigh = 21.0f;
    // Its deck on legs, a hole through the middle
    for (const float su : {-1.0f, 1.0f})
    {
        for (const float sv : {-1.0f, 1.0f})
        {
            w.Box(Finish::ConcreteDark, {u + su * (kSide - 0.3f) - 0.5f, 0.0f, v + sv * (kSide - 0.3f) - 0.5f}, {u + su * (kSide - 0.3f) + 0.5f, 0.25f, v + sv * (kSide - 0.3f) + 0.5f});
            w.Box(Finish::Warning, {u + su * (kSide - 0.3f) - 0.2f, 0.25f, v + sv * (kSide - 0.3f) - 0.2f}, {u + su * (kSide - 0.3f) + 0.2f, kDeck - 0.3f, v + sv * (kSide - 0.3f) + 0.2f});
        }
        w.Box(Finish::Warning, {u - kSide, kDeck - 0.3f, v + su * (kSide - 0.15f) - 0.15f}, {u + kSide, kDeck - 0.06f, v + su * (kSide - 0.15f) + 0.15f}, false);
        w.Box(Finish::Warning, {u + su * (kSide - 0.15f) - 0.15f, kDeck - 0.29f, v - kSide + 0.3f}, {u + su * (kSide - 0.15f) + 0.15f, kDeck - 0.07f, v + kSide - 0.3f}, false);
        w.Beam(Finish::Steel, {u + su * (kSide - 0.3f), 0.4f, v - kSide + 0.3f}, {u + su * (kSide - 0.3f), kDeck - 0.35f, v + kSide - 0.3f}, 0.12f, 0.12f);
    }
    constexpr float kHole = 0.4f;
    w.Box(Finish::Grate, {u - kSide, kDeck - 0.06f, v - kSide}, {u + kSide, kDeck, v - kHole});
    w.Box(Finish::Grate, {u - kSide, kDeck - 0.06f, v + kHole}, {u + kSide, kDeck, v + kSide});
    w.Box(Finish::Grate, {u - kSide, kDeck - 0.06f, v - kHole}, {u - kHole, kDeck, v + kHole});
    w.Box(Finish::Grate, {u + kHole, kDeck - 0.06f, v - kHole}, {u + kSide, kDeck, v + kHole});
    w.Stair(u + 1.6f, v - kSide - 0.28f * std::ceil(kDeck / 0.18f), 1.3f, 0.0f, kDeck);
    w.Rail({u - kSide + 0.04f, kDeck, v - kSide + 0.04f}, {u + 0.9f, kDeck, v - kSide + 0.04f});
    w.Rail({u + 2.3f, kDeck, v - kSide + 0.04f}, {u + kSide - 0.04f, kDeck, v - kSide + 0.04f});
    w.Rail({u - kSide + 0.04f, kDeck, v + kSide - 0.04f}, {u + kSide - 0.04f, kDeck, v + kSide - 0.04f});
    for (const float su : {-1.0f, 1.0f})
    {
        w.Rail({u + su * (kSide - 0.04f), kDeck, v - kSide + 0.04f}, {u + su * (kSide - 0.04f), kDeck, v + kSide - 0.04f});
    }
    // The mast over it, drawing in to its crown
    const auto leg = [&](float su, float sv, float y)
    {
        const float r = glm::mix(2.2f, 0.7f, (y - kDeck) / (kHigh - kDeck));
        return glm::vec3(u + su * r, y, v + sv * r);
    };
    for (const float su : {-1.0f, 1.0f})
    {
        for (const float sv : {-1.0f, 1.0f})
        {
            w.Beam(Finish::Steel, leg(su, sv, kDeck), leg(su, sv, kHigh), 0.2f, 0.2f, true);
        }
    }
    int turn = 0;
    for (float y = kDeck + 3.3f; y < kHigh - 0.5f; y += 3.05f, ++turn)
    {
        const float over = std::min(y + 3.05f, kHigh);
        const float s = turn % 2 == 0 ? 1.0f : -1.0f;
        for (const float k : {-1.0f, 1.0f})
        {
            w.Rod(Finish::Steel, leg(-1.0f, k, y), leg(1.0f, k, y), 0.1f);
            w.Rod(Finish::Steel, leg(k, -1.0f, y), leg(k, 1.0f, y), 0.1f);
            w.Rod(Finish::Steel, leg(-s, k, y), leg(s, k, over), 0.07f);
            w.Rod(Finish::Steel, leg(k, -s, y), leg(k, s, over), 0.07f);
        }
    }
    w.Box(Finish::Warning, {u - 0.95f, kHigh, v - 0.95f}, {u + 0.95f, kHigh + 0.35f, v + 0.95f});
    w.Beacon({u, kHigh + 0.35f, v});
    // What turns, hung in it, and the string going down
    w.Rod(Finish::DarkSteel, {u, kHigh, v}, {u, 11.6f, v}, 0.09f);
    w.Box(Finish::Warning, {u - 0.45f, 10.2f, v - 0.35f}, {u + 0.45f, 11.6f, v + 0.35f}, false);
    w.Round(Finish::DarkSteel, {u, 9.5f, v}, 0.42f, 0.7f, false);
    w.Round(Finish::Steel, {u, 0.0f, v}, 0.17f, 9.5f);
    w.Round(Finish::DarkSteel, {u, kDeck - 0.03f, v}, 1.1f, 0.16f, false);
    w.Round(Finish::ConcreteDark, {u, 0.0f, v}, 1.5f, 0.35f);
    // Lengths of it stood in the corner of the mast
    for (int i = 0; i < 7; ++i)
    {
        const float x = u - 1.5f + 0.22f * static_cast<float>(i);
        w.Rod(Finish::Steel, {x, kDeck, v + 1.75f}, {glm::mix(x, u - 0.3f, 0.55f), 11.4f, v + 1.12f}, 0.13f);
    }
    w.Bump({u - 1.65f, kDeck, v + 1.6f}, {u - 0.05f, kDeck + 2.4f, v + 1.9f});
    w.Prop("console", {u - 2.5f, kDeck, v - 0.6f}, 90.0f);
    // The cores it has brought up, under a roof
    const float shed = -half + 4.0f;
    for (const float cu : {-half + 0.7f, -half + 7.3f})
    {
        for (const float cv : {2.0f, 5.8f})
        {
            w.Box(Finish::DarkSteel, {cu - 0.07f, 0.0f, cv - 0.07f}, {cu + 0.07f, cv < 3.0f ? 2.9f : 2.5f, cv + 0.07f});
        }
    }
    w.Turned(Finish::Roofing, {shed, 2.77f, 3.9f}, {7.4f, 0.08f, 4.9f}, {6.0f, 0.0f, 0.0f});
    w.Roof(-half + 0.3f, 1.5f, -half + 7.7f, 6.3f, 2.8f, true);
    for (int i = 0; i < 3; ++i)
    {
        w.Prop("racking", {-half + 1.9f + 2.25f * static_cast<float>(i), 0.0f, 5.0f}, 180.0f);
    }
    w.Prop("workbench", {-half + 2.2f, 0.0f, 2.6f}, 180.0f);
    // What comes up with them settles in a pit
    const float p0 = -half + 1.2f;
    const float p1 = -half + 5.2f;
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {p0, 9.6f}, {p1, 9.6f}, 0.0f, 0.9f, 0.25f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {p0, 17.6f}, {p1, 17.6f}, 0.0f, 0.9f, 0.25f, {}, -1.0f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {p0 + 0.125f, 9.725f}, {p0 + 0.125f, 17.475f}, 0.0f, 0.9f, 0.25f, {}, 1.0f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {p1 - 0.125f, 9.725f}, {p1 - 0.125f, 17.475f}, 0.0f, 0.9f, 0.25f, {}, -1.0f);
    w.Box(Finish::Soil, {p0 + 0.2f, 0.0f, 9.7f}, {p1 - 0.2f, 0.62f, 17.5f});
    w.Pipe(Finish::DarkSteel, {{u - kSide + 0.4f, 1.9f, 14.0f}, {p1 - 1.0f, 1.2f, 14.0f}, {p1 - 1.0f, 0.55f, 14.0f}}, 0.26f, 0.4f);
    // And what was cut is heaped
    w.Mesh(Finish::Rock, Lathe({{3.8f, 0.0f}, {2.5f, 1.0f}, {1.2f, 1.9f}, {0.4f, 2.2f}, {0.01f, 2.25f}}, {u - 5.4f, 0.0f, size.deep - 5.0f}, 0.0f, 13), true);
    // Where the crew sleeps, and how it got here
    Works home = w;
    home.origin = w.Ground(half - 4.6f, 7.2f);
    OutpostHalls::Modules(home, 2, 1, {});
    w.Vehicle("crawler", {3.6f, 0.0f, 19.0f}, random.Chance(0.5f) ? 0.0f : 180.0f);
    w.Prop("generator", {u + 5.6f, 0.0f, size.deep - 3.0f}, 180.0f);
    w.Drums({3.4f, 0.0f, 4.0f}, 5);
    w.Pallets({6.6f, 0.0f, 4.0f}, 2);
    w.Post({-half + 1.0f, 0.0f, size.deep - 1.0f}, {1.2f, 0.0f, -1.2f}, 7.5f, kFlood, 60.0f, 24.0f);
    w.Post({6.4f, 0.0f, size.deep - 0.8f}, {-1.2f, 0.0f, -1.2f}, 7.5f, kFlood, 60.0f, 24.0f);
    w.Lamp({u, 9.0f, v}, {0.0f, -1.0f, 0.0f}, kWarm, 26.0f, 14.0f, 90.0f, 150.0f, false);
}

// What the outpost drinks: bores, the house over their valves, and what they fill
void Wells(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    w.Floor(Ground::Gravel, -half, 0.0f, half, size.deep);
    constexpr float kMain = 0.34f;
    const float line = 12.4f;
    for (int i = 0; i < 4; ++i)
    {
        const float u = -half + 3.4f + 4.6f * static_cast<float>(i);
        const float v = 6.6f;
        w.Floor(Ground::Yard, u - 1.7f, v - 1.7f, u + 1.7f, v + 1.7f);
        // Its casing, the pump on it, and what stops it
        w.Round(Finish::DarkSteel, {u, 0.0f, v}, 1.0f, 0.5f);
        w.Round(Finish::Steel, {u, 0.5f, v}, 0.62f, 0.12f, false);
        w.Round(Finish::Panel, {u, 0.62f, v}, 0.52f, 1.2f);
        w.Round(Finish::DarkSteel, {u, 1.82f, v}, 0.6f, 0.1f, false);
        w.Round(Finish::Panel, {u, 1.92f, v}, 0.44f, 0.6f);
        for (int k = 0; k < 6; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 6.0f;
            w.Rod(Finish::DarkSteel, {u + 0.235f * std::cos(a), 1.95f, v + 0.235f * std::sin(a)}, {u + 0.235f * std::cos(a), 2.48f, v + 0.235f * std::sin(a)}, 0.05f);
        }
        w.Pipe(Finish::Steel, {{u, 1.05f, v}, {u, 1.05f, v + 2.6f}, {u, kMain, v + 3.3f}, {u, kMain, line}}, 0.24f, 0.4f, true);
        w.Flange({u, 1.05f, v + 0.6f}, {0.0f, 0.0f, 1.0f}, 0.24f);
        w.Flange({u, 1.05f, v + 1.9f}, {0.0f, 0.0f, 1.0f}, 0.24f);
        w.Flange({u, kMain, line - 0.4f}, {0.0f, 0.0f, 1.0f}, 0.24f);
        w.Round(Finish::DarkSteel, {u, 0.88f, v + 1.5f}, 0.42f, 0.34f, false);
        w.Rod(Finish::DarkSteel, {u, 1.2f, v + 1.5f}, {u, 1.62f, v + 1.5f}, 0.05f);
        MeshData hand = Lathe({{0.2f, -0.02f}, {0.24f, -0.02f}, {0.24f, 0.02f}, {0.2f, 0.02f}, {0.2f, -0.02f}}, {u, 1.62f, v + 1.5f}, 0.0f, 18);
        w.Mesh(Finish::Red, hand);
        w.Rod(Finish::DarkSteel, {u - 0.21f, 1.62f, v + 1.5f}, {u + 0.21f, 1.62f, v + 1.5f}, 0.03f);
        w.Rod(Finish::DarkSteel, {u, 1.62f, v + 1.29f}, {u, 1.62f, v + 1.71f}, 0.03f);
        w.Sign(std::to_string(i + 1), {u, 1.45f, v - 0.27f}, 0.0f, 0.22f, Sign::Style::Painted, 0.4f);
        // Rails about it, one side open
        for (const float s : {-1.0f, 1.0f})
        {
            w.Rail({u + s * 1.6f, 0.0f, v - 1.6f}, {u + s * 1.6f, 0.0f, v + 1.6f});
        }
        w.Rail({u - 1.6f, 0.0f, v - 1.6f}, {u + 1.6f, 0.0f, v - 1.6f});
    }
    // All of it to the tanks along one pipe
    const float to = half - 7.0f;
    w.Pipe(Finish::Steel, {{-half + 2.9f, kMain, line}, {to, kMain, line}, {to, kMain, size.deep - 8.9f}}, 0.32f, 0.6f, true);
    w.Flange({-half + 2.94f, kMain, line}, {1.0f, 0.0f, 0.0f}, 0.32f);
    w.Flange({to - 1.0f, kMain, line}, {1.0f, 0.0f, 0.0f}, 0.32f);
    for (float u = -half + 5.6f; u < to; u += 4.6f)
    {
        w.Box(Finish::ConcreteDark, {u - 0.25f, 0.0f, line - 0.3f}, {u + 0.25f, 0.2f, line + 0.3f}, false);
    }
    w.Prop("tank_c", {to, 0.0f, size.deep - 6.2f}, 0.0f);
    w.Prop("tank_a", {half - 2.4f, 0.0f, 3.6f}, 0.0f);
    // The house over the valves
    Works house = w;
    house.origin = w.Ground(-half + 6.2f, size.deep - 8.0f);
    OutpostHalls::Cabin(house, 8.0f, 5.4f, OutpostHalls::Room::Watch, {});
    w.Prop("generator", {-half + 13.4f, 0.0f, size.deep - 3.4f}, 180.0f);
    w.Vehicle("mule", {half - 7.4f, 0.0f, 4.0f}, random.Range(140.0f, 220.0f));
    w.Prop("survey_crate", {half - 10.6f, 0.0f, 3.0f}, 15.0f);
    w.Post({-half + 0.8f, 0.0f, 10.2f}, {1.4f, 0.0f, -0.6f}, 6.5f, kSodium, 42.0f, 21.0f);
    w.Post({half - 1.0f, 0.0f, 9.0f}, {-1.4f, 0.0f, 0.6f}, 6.5f, kSodium, 42.0f, 21.0f);
}

// Where ships came down before there was an outpost, somebody still using it
void OldPad(Works& w, const Size& size)
{
    Random& random = w.kit.random;
    const float half = size.wide * 0.5f;
    const float mid = 18.0f;
    constexpr float kRadius = 14.0f;
    const glm::vec2 centre = w.Ground(0.0f, mid);
    // Cracked across, what grows come up in it
    OutpostGround& ground = w.kit.ground;
    ground.Ring(Ground::White, centre, 9.0f, 0.35f);
    ground.Ring(Ground::Warning, centre, kRadius - 0.6f, 0.3f);
    ground.Disc(Ground::Pad, centre, kRadius);
    w.Floor(Ground::Gravel, -half, 0.0f, half, size.deep);
    if (random.Chance(0.75f))
    {
        w.Shuttle({0.0f, 0.0f, mid}, random.Range(-40.0f, 40.0f), true);
    }
    else
    {
        HullPiece(w, {0.0f, 0.0f, mid}, random.Range(-50.0f, 50.0f), 3.2f, 12.0f, 70.0f, HullPaint(random));
    }
    // The lights round it, most of them gone
    for (int i = 0; i < 12; ++i)
    {
        const float a = kTau * (static_cast<float>(i) + 0.5f) / 12.0f;
        const glm::vec3 at{(kRadius + 0.7f) * std::sin(a), 0.0f, mid + (kRadius + 0.7f) * std::cos(a)};
        if (random.Chance(0.2f))
        {
            w.Turned(Finish::DarkSteel, at + glm::vec3(0.3f, 0.1f, 0.2f), {0.16f, 0.16f, 0.7f}, {0.0f, random.Range(0.0f, 180.0f), 0.0f}, false);
            continue;
        }
        w.Box(Finish::DarkSteel, at + glm::vec3(-0.08f, 0.0f, -0.08f), at + glm::vec3(0.08f, 0.6f, 0.08f), false);
        w.Box(random.Chance(0.4f) ? Finish::Lit : Finish::GlassDark, at + glm::vec3(-0.12f, 0.6f, -0.12f), at + glm::vec3(0.12f, 0.8f, 0.12f), false);
    }
    // A container somebody lives in, a sheet out from it over a table
    w.OpenContainer({-half + 3.0f, 0.0f, 8.4f}, 180.0f, BoxColour(random), 6.06f);
    for (const float s : {-1.0f, 1.0f})
    {
        w.Rod(Finish::DarkSteel, {-half + 3.0f + s * 1.2f, 0.0f, 1.9f}, {-half + 3.0f + s * 1.2f, 2.16f, 1.9f}, 0.06f);
        w.Rod(Finish::Rubber, {-half + 3.0f + s * 1.2f, 2.12f, 1.9f}, {-half + 3.0f + s * 1.5f, 0.0f, 0.7f}, 0.015f);
    }
    w.Turned(Finish::Green, {-half + 3.0f, 2.36f, 3.6f}, {2.6f, 0.03f, 3.62f}, {std::atan2(-0.42f, 3.6f) * 57.29578f, 0.0f, 0.0f}, false);
    w.Prop("scene_bedroll", {-half + 3.0f, 0.16f, 9.6f}, 0.0f, false);
    w.Prop("cabinet_a", {-half + 2.3f, 0.16f, 10.9f}, 0.0f);
    w.Prop("table", {-half + 3.0f, 0.0f, 3.3f}, random.Range(-12.0f, 12.0f));
    w.Prop("generator", {-half + 6.0f, 0.0f, 10.4f}, 90.0f);
    w.Lamp({-half + 3.0f, 2.3f, 4.6f}, {0.0f, -0.8f, -0.4f}, kWarm, 14.0f, 10.0f, 100.0f, 160.0f, true, 0.08f);
    w.Drums({half - 3.4f, 0.0f, 3.0f}, 4);
    w.Pallets({half - 3.0f, 0.0f, 6.6f}, random.Int(1, 2));
    w.Container({half - 2.6f, 0.0f, size.deep - 5.0f}, random.Range(-8.0f, 8.0f), BoxColour(random));
    // Its wall against the blast, fallen in the middle
    for (int i = 0; i < 9; ++i)
    {
        const float u = -9.0f + 2.25f * static_cast<float>(i);
        const bool down = i == 4 || i == 5;
        if (down)
        {
            w.Turned(Finish::Concrete, {u, 0.22f, size.deep - 2.6f}, {2.1f, 0.35f, 2.6f}, {random.Range(-6.0f, 6.0f), random.Range(-14.0f, 14.0f), 0.0f});
            continue;
        }
        w.Box(Finish::Concrete, {u - 1.05f, 0.0f, size.deep - 1.6f}, {u + 1.05f, 2.7f, size.deep - 1.25f});
        w.Box(Finish::ConcreteDark, {u - 1.12f, 0.0f, size.deep - 2.2f}, {u + 1.12f, 0.3f, size.deep - 0.8f});
    }
    w.Post({half - 1.0f, 0.0f, 9.0f}, {-1.6f, 0.0f, 0.6f}, 6.5f, kSodium, 42.0f, 21.0f);
}

} // namespace

Size SizeOf(Kind kind) { return kEntries[static_cast<size_t>(kind)].size; }

const char* NameOf(Kind kind) { return kEntries[static_cast<size_t>(kind)].name; }

void EngineBell(Works& w, const glm::vec3& at, float tip, float turn, float radius)
{
    // Its throat at the origin, opening upward: turned over it stands on its rim
    std::vector<glm::vec2> bell;
    for (int i = 0; i <= 9; ++i)
    {
        const float t = static_cast<float>(i) / 9.0f;
        bell.push_back({radius * (0.3f + 0.7f * std::pow(t, 0.62f)), radius * 1.75f * t});
    }
    const float length = radius * 1.75f;
    const bool over = tip > 170.0f;
    const glm::mat4 place = glm::translate(glm::mat4(1.0f), at + glm::vec3(0.0f, over ? length : 0.0f, 0.0f)) * glm::rotate(glm::mat4(1.0f), glm::radians(turn), glm::vec3(0.0f, 1.0f, 0.0f)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(tip), glm::vec3(1.0f, 0.0f, 0.0f));
    w.Mesh(Finish::DarkSteel, Lathe(bell, glm::vec3(0.0f), radius * 0.035f, 28), place, true);
    for (const float t : {0.3f, 0.55f, 0.8f, 0.985f})
    {
        const float r = radius * (0.3f + 0.7f * std::pow(t, 0.62f));
        const float y = length * t;
        const float k = radius * 0.03f;
        w.Mesh(Finish::Steel, Lathe({{r, y - k}, {r + k * 1.6f, y - k * 0.6f}, {r + k * 1.6f, y + k * 0.6f}, {r, y + k}, {r, y - k}}, glm::vec3(0.0f), 0.0f, 28), place, false);
    }
    w.Mesh(Finish::Rust, Lathe({{radius * 0.42f, -radius * 0.42f}, {radius * 0.42f, -radius * 0.1f}, {radius * 0.3f, 0.02f}}, glm::vec3(0.0f), radius * 0.03f, 20), place, true);
    // The plate its fuel came in through, closing the throat
    w.Mesh(Finish::Steel, Lathe({{0.0f, -radius * 0.3f}, {radius * 0.4f, -radius * 0.3f}, {radius * 0.4f, -radius * 0.24f}, {0.0f, -radius * 0.24f}}, glm::vec3(0.0f), 0.0f, 20), place, false);
    for (int i = 0; i < 9; ++i)
    {
        const float a = kTau * static_cast<float>(i) / 8.0f;
        const float out = i == 8 ? 0.0f : radius * 0.24f;
        const glm::vec3 port{out * std::sin(a), -radius * 0.32f, out * std::cos(a)};
        w.Mesh(Finish::DarkSteel, Lathe({{0.0f, -0.04f}, {radius * 0.06f, -0.04f}, {radius * 0.06f, 0.04f}, {0.0f, 0.04f}}, port, 0.0f, 10), place, false);
    }
}

void HullPiece(Works& w, const glm::vec3& at, float turn, float radius, float length, float open, const glm::vec3& paint)
{
    Works own{w.kit, w.Ground(at.x, at.z), w.yaw + turn, w.base + at.y};
    // A tube along v, resting on its belly, its top `open` degrees wide missing
    const float middle = radius * 0.94f;
    constexpr int kSides = 26;
    const auto arc = [&](float r, float gap)
    {
        std::vector<glm::vec2> line;
        for (int i = 0; i <= kSides; ++i)
        {
            const float a = glm::radians(90.0f - gap * 0.5f - (360.0f - gap) * static_cast<float>(i) / static_cast<float>(kSides));
            line.push_back({r * std::cos(a), middle + r * std::sin(a)});
        }
        std::reverse(line.begin(), line.end());
        return line;
    };
    const float half = length * 0.5f;
    // Wound to have its outside out
    std::vector<glm::vec2> skin = arc(radius - 0.12f, open);
    std::reverse(skin.begin(), skin.end());
    own.Mesh(Finish::Steel, Shell(skin, -half, half, 0.1f), glm::mat4(1.0f), true, &paint);
    // Torn at one end, a strip of it missing farther
    std::vector<glm::vec2> strip = arc(radius - 0.12f, std::min(open + 130.0f, 300.0f));
    std::reverse(strip.begin(), strip.end());
    own.Mesh(Finish::Steel, Shell(strip, half, half + length * 0.16f, 0.1f), glm::mat4(1.0f), true, &paint);
    // Frames inside it
    const int frames = std::max(2, static_cast<int>(std::round(length / 1.9f)));
    for (int i = 0; i <= frames; ++i)
    {
        const float v = glm::mix(-half + 0.12f, half - 0.12f, static_cast<float>(i) / static_cast<float>(frames));
        std::vector<glm::vec2> rib = arc(radius - 0.38f, open + 1.5f);
        std::reverse(rib.begin(), rib.end());
        own.Mesh(Finish::DarkSteel, Shell(rib, v - 0.06f, v + 0.06f, 0.28f), false);
    }
    // What is left of its deck
    const float deck = middle - radius * 0.55f;
    const float wide = std::sqrt(std::max(0.1f, (radius - 0.4f) * (radius - 0.4f) - (deck - middle) * (deck - middle)));
    own.Box(Finish::Grate, {-wide, deck - 0.08f, -half + 0.2f}, {wide, deck, half - 0.3f});
    const float run = std::max(1.2f, deck * 2.6f);
    own.Turned(Finish::Grate, {0.0f, deck * 0.5f - 0.05f, -half + 0.2f - run * 0.5f}, {1.5f, 0.08f, std::sqrt(run * run + deck * deck)}, {-std::atan2(deck, run) * 57.29578f, 0.0f, 0.0f});
    for (const float s : {-1.0f, 1.0f})
    {
        // Pipes along it, broken off
        const auto on = [&](float over) { return s * (std::sqrt((radius - 0.38f) * (radius - 0.38f) - over * over) - 0.03f); };
        own.Rod(Finish::Rust, {on(0.5f), middle + 0.5f, -half - 0.25f}, {on(0.5f), middle + 0.5f, half * 0.6f}, 0.12f);
        own.Rod(Finish::Steel, {on(0.78f), middle + 0.78f, -half + 0.1f}, {on(0.78f), middle + 0.78f, half + 0.2f}, 0.08f);
        // Chocked
        own.Turned(Finish::Wood, {s * radius * 0.62f, radius * 0.1f, -half * 0.6f}, {0.5f, radius * 0.22f, 0.4f}, {0.0f, 0.0f, s * 28.0f}, false);
        own.Turned(Finish::Wood, {s * radius * 0.62f, radius * 0.1f, half * 0.6f}, {0.5f, radius * 0.22f, 0.4f}, {0.0f, 0.0f, s * 28.0f}, false);
    }
}

void Bridge(Works& w, float span)
{
    // Up one side, over, and down the other
    const float half = span * 0.5f;
    constexpr float kWide = 2.2f;
    const int steps = static_cast<int>(std::ceil(kBridgeHigh * 0.5f / 0.18f));
    const float run = 0.28f * static_cast<float>(steps);
    const float mid = kBridgeDeep * 0.5f;
    // Its walk, roofed in glass
    w.Box(Finish::Grate, {-half - kWide, kBridgeHigh - 0.3f, mid - kWide * 0.5f}, {half + kWide, kBridgeHigh, mid + kWide * 0.5f});
    for (const float s : {-1.0f, 1.0f})
    {
        const float v = mid + s * (kWide * 0.5f + 0.06f);
        w.Box(Finish::Warning, {-half, kBridgeHigh - 0.42f, v - 0.06f}, {half, kBridgeHigh + 0.12f, v + 0.06f});
        for (const float end : {-1.0f, 1.0f})
        {
            // Flush where its stairs come up, a kerb on the side with none
            const float a = end * half;
            const float b = end * (half + kWide);
            w.Box(Finish::Warning, {std::min(a, b), kBridgeHigh - 0.42f, v - 0.06f}, {std::max(a, b), kBridgeHigh + (s < 0.0f ? -0.02f : 0.12f), v + 0.06f});
            if (s > 0.0f)
            {
                w.Rail({a, kBridgeHigh, v - 0.1f}, {b, kBridgeHigh, v - 0.1f});
            }
        }
        w.Box(Finish::Trim, {-half - kWide, kBridgeHigh + 2.45f, v - 0.05f}, {half + kWide, kBridgeHigh + 2.57f, v + 0.05f}, false);
        const int bays = static_cast<int>(std::round(span / 2.2f));
        for (int i = 0; i <= bays; ++i)
        {
            const float u = glm::mix(-half, half, static_cast<float>(i) / static_cast<float>(bays));
            w.Box(Finish::Trim, {u - 0.045f, kBridgeHigh + 0.12f, v - 0.045f}, {u + 0.045f, kBridgeHigh + 2.45f, v + 0.045f}, false);
        }
        w.Box(Finish::Glass, {-half, kBridgeHigh + 0.14f, v - 0.012f}, {half, kBridgeHigh + 1.3f, v + 0.012f}, false);
        w.Bump({-half, kBridgeHigh, v - 0.05f}, {half, kBridgeHigh + 1.3f, v + 0.05f});
    }
    w.Box(Finish::Roofing, {-half - kWide - 0.2f, kBridgeHigh + 2.57f, mid - kWide * 0.5f - 0.35f}, {half + kWide + 0.2f, kBridgeHigh + 2.68f, mid + kWide * 0.5f + 0.35f});
    w.Roof(-half - kWide - 0.2f, mid - kWide * 0.5f - 0.35f, half + kWide + 0.2f, mid + kWide * 0.5f + 0.35f, kBridgeHigh + 2.57f, true);
    for (const float s : {-1.0f, 1.0f})
    {
        // Two flights each side, a landing halfway, turning back on themselves
        const float u = s * (half + kWide * 0.5f);
        const float edge = s * (half + kWide);
        w.Stair(u, mid - kWide * 0.5f - 0.06f - run, 1.7f, kBridgeHigh * 0.5f, kBridgeHigh, true, 1.0f);
        const float land = mid - kWide * 0.5f - 0.06f - run;
        w.Box(Finish::Grate, {std::min(u - s * 0.9f, u + s * 2.9f), kBridgeHigh * 0.5f - 0.12f, land - 1.5f}, {std::max(u - s * 0.9f, u + s * 2.9f), kBridgeHigh * 0.5f - 0.004f, land});
        w.Stair(u + s * 1.95f, land + run, 1.7f, 0.0f, kBridgeHigh * 0.5f, true, -1.0f);
        w.Rail({std::min(u - s * 0.86f, u + s * 2.86f), kBridgeHigh * 0.5f, land - 1.46f}, {std::max(u - s * 0.86f, u + s * 2.86f), kBridgeHigh * 0.5f, land - 1.46f});
        for (const float pu : {u - s * 0.86f, u + s * 2.86f})
        {
            w.Rail({pu, kBridgeHigh * 0.5f, land - 1.46f}, {pu, kBridgeHigh * 0.5f, land - 0.04f});
        }
        for (const float pu : {u - s * 0.82f, u + s * 2.82f})
        {
            w.Box(Finish::DarkSteel, {pu - 0.08f, 0.0f, land - 1.4f}, {pu + 0.08f, kBridgeHigh * 0.5f - 0.12f, land - 1.24f});
        }
        w.Rail({edge - s * 0.05f, kBridgeHigh, mid - kWide * 0.5f}, {edge - s * 0.05f, kBridgeHigh, mid + kWide * 0.5f});
        // Its legs, and a brace of posts up to its roof
        for (const float v : {mid - kWide * 0.5f + 0.2f, mid + kWide * 0.5f - 0.2f})
        {
            w.Box(Finish::DarkSteel, {u - 0.16f, 0.0f, v - 0.16f}, {u + 0.16f, kBridgeHigh - 0.3f, v + 0.16f});
        }
        for (const float v : {mid - kWide * 0.5f - 0.06f, mid + kWide * 0.5f + 0.06f})
        {
            w.Box(Finish::Trim, {edge - s * 0.12f - 0.05f, kBridgeHigh + 0.12f, v - 0.05f}, {edge - s * 0.12f + 0.05f, kBridgeHigh + 2.45f, v + 0.05f}, false);
        }
    }
    for (const float u : {-half * 0.55f, half * 0.55f})
    {
        w.Lamp({u, kBridgeHigh + 2.45f, mid}, {0.0f, -1.0f, 0.0f}, kWarm, 10.0f, 9.0f, 115.0f, 165.0f);
    }
}

void Build(Works& w, Kind kind)
{
    const Size size = SizeOf(kind);
    switch (kind)
    {
    case Kind::Garden: Garden(w, size); break;
    case Kind::Market: Market(w, size); break;
    case Kind::Boneyard: Boneyard(w, size); break;
    case Kind::Containers: Containers(w, size); break;
    case Kind::Tanks: Tanks(w, size); break;
    case Kind::Range: Range(w, size); break;
    case Kind::Solar: Solar(w, size); break;
    case Kind::Comms: Comms(w, size); break;
    case Kind::Vehicles: Vehicles(w, size); break;
    case Kind::Power: Power(w, size); break;
    case Kind::Headframe: Headframe(w, size); break;
    case Kind::Terrace: Terrace(w, size); break;
    case Kind::Cooling: Cooling(w, size); break;
    case Kind::Silos: Silos(w, size); break;
    case Kind::Court: Court(w, size); break;
    case Kind::Slipway: Slipway(w, size); break;
    case Kind::Growhouses: Growhouses(w, size); break;
    case Kind::Drill: Drill(w, size); break;
    case Kind::Wells: Wells(w, size); break;
    case Kind::OldPad: OldPad(w, size); break;
    case Kind::Count:
    case Kind::All: break;
    }
}

std::shared_ptr<Outpost::Layout> Alone(Kind kind, uint32_t seed, float yaw)
{
    auto made = std::make_shared<Outpost::Layout>();
    OutpostGround ground;
    ground.worn = 0.35f;
    OutpostStyle style;
    style.abandoned = true;
    style.lit = 0.0f;
    Random random(seed);
    Outpost::Kit kit{*made, ground, style, random};
    static const glm::vec3 kPanels[] = {{0.46f, 0.46f, 0.44f}, {0.52f, 0.49f, 0.42f}, {0.36f, 0.40f, 0.41f}, {0.50f, 0.36f, 0.24f}, {0.33f, 0.39f, 0.33f}};
    kit.panel = kPanels[random.Int(0, 4)];
    kit.top = kAloneTop;
    Works works{kit, {0.0f, 0.0f}, yaw};
    Build(works, kind);
    // Nobody left anything to drive out there
    std::erase_if(made->props, [](const auto& thing) { return thing.name.starts_with("vehicle_"); });
    ground.Draw(kAloneTop, 0.0f, made->solid);
    return made;
}

} // namespace OutpostAreas
} // namespace pred
