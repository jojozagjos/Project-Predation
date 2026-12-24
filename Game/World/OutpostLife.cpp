#include "Game/World/OutpostLife.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/Exhaust.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/PartBuilder.h"
#include "Game/World/PropKit.h"
#include "Game/World/ShipMap.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace pred
{
namespace
{
uint32_t Mixed(uint32_t a, uint32_t b)
{
    uint32_t h = a * 2654435761u ^ (b + 0x9E3779B9u) * 2246822519u;
    h ^= h >> 15;
    h *= 3266489917u;
    return h ^ (h >> 13);
}

float Share(uint32_t h) { return static_cast<float>(h & 0xFFFFu) / 65535.0f; }

float Smoothed(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// What the haulers that call at outposts are painted, over and under and the stripe
struct Livery
{
    glm::vec3 primary;
    glm::vec3 secondary;
    glm::vec3 accent;
};
constexpr Livery kLiveries[] = {
    {{0.46f, 0.45f, 0.42f}, {0.12f, 0.12f, 0.12f}, {0.55f, 0.13f, 0.08f}}, {{0.2f, 0.27f, 0.32f}, {0.1f, 0.11f, 0.12f}, {0.75f, 0.7f, 0.6f}},
    {{0.42f, 0.33f, 0.16f}, {0.11f, 0.1f, 0.09f}, {0.14f, 0.14f, 0.15f}},  {{0.2f, 0.26f, 0.2f}, {0.09f, 0.1f, 0.09f}, {0.72f, 0.5f, 0.12f}},
    {{0.33f, 0.14f, 0.11f}, {0.1f, 0.09f, 0.09f}, {0.6f, 0.58f, 0.54f}},   {{0.5f, 0.52f, 0.53f}, {0.16f, 0.2f, 0.26f}, {0.12f, 0.3f, 0.48f}},
};

bool Glows(const std::string& name) { return name.rfind("fx_engine_glow", 0) == 0 || name.rfind("fx_lift_glow", 0) == 0; }

// A blade of a wind turbine: thick at its root, thinning and twisting to its tip, up from the hub
MeshData Blade(float length)
{
    MeshData mesh;
    constexpr int kAlong = 12;
    constexpr int kRound = 10;
    std::vector<glm::vec3> points;
    for (int i = 0; i <= kAlong; ++i)
    {
        const float t = static_cast<float>(i) / kAlong;
        const float root = 1.0f - Smoothed(t / 0.18f);
        const float chord = glm::mix(glm::mix(1.9f, 0.45f, t), 0.9f, root);
        const float thick = glm::mix(glm::mix(0.34f, 0.07f, t), 0.9f, root);
        const float twist = glm::radians(glm::mix(24.0f, 3.0f, std::sqrt(t)));
        for (int k = 0; k < kRound; ++k)
        {
            const float a = glm::two_pi<float>() * static_cast<float>(k) / kRound;
            const glm::vec2 p{(std::cos(a) * 0.5f + 0.22f * (1.0f - root)) * chord, std::sin(a) * 0.5f * thick};
            points.push_back({p.x * std::cos(twist) - p.y * std::sin(twist), 0.3f + t * length, p.x * std::sin(twist) + p.y * std::cos(twist)});
        }
    }
    const auto at = [&](int i, int k) { return points[static_cast<size_t>(i * kRound + (k % kRound))]; };
    const auto face = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& middle)
    {
        glm::vec3 normal = glm::cross(b - a, c - a);
        if (glm::length(normal) < 1e-8f)
        {
            return;
        }
        normal = glm::normalize(normal);
        const bool out = glm::dot(normal, (a + b + c) / 3.0f - middle) > 0.0f;
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec3& p : {a, out ? b : c, out ? c : b})
        {
            mesh.vertices.push_back({p, out ? normal : -normal, {p.x * 0.5f, p.y * 0.5f}, 0xFFFFFFFFu});
        }
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2});
    };
    for (int i = 0; i < kAlong; ++i)
    {
        glm::vec3 middle{0.0f};
        for (int k = 0; k < kRound; ++k)
        {
            middle += (at(i, k) + at(i + 1, k)) / static_cast<float>(kRound * 2);
        }
        for (int k = 0; k < kRound; ++k)
        {
            face(at(i, k), at(i, k + 1), at(i + 1, k + 1), middle);
            face(at(i, k), at(i + 1, k + 1), at(i + 1, k), middle);
        }
    }
    glm::vec3 tip{0.0f};
    for (int k = 0; k < kRound; ++k)
    {
        tip += at(kAlong, k) / static_cast<float>(kRound);
    }
    for (int k = 0; k < kRound; ++k)
    {
        face(at(kAlong, k), at(kAlong, k + 1), tip + glm::vec3(0.0f, 0.12f, 0.0f), tip - glm::vec3(0.0f, 1.0f, 0.0f));
    }
    return mesh;
}

constexpr glm::vec3 kWhite{0.72f, 0.72f, 0.7f};
constexpr glm::vec3 kSteel{0.3f, 0.31f, 0.32f};

// About its hub, facing -z
ModelAsset Blades(int count)
{
    ModelAsset model;
    model.name = "outpost_blades_" + std::to_string(count);
    PartBuilder b{model};
    b.Cylinder("hub", {0.0f, 0.0f, 0.1f}, 1.9f, 1.7f, {90.0f, 0.0f, 0.0f}, kWhite, 0.5f, 0.2f);
    b.Cylinder("hub_nose", {0.0f, 0.0f, -0.95f}, 1.2f, 0.45f, {90.0f, 0.0f, 0.0f}, kWhite * 0.9f, 0.5f, 0.2f);
    const MeshData blade = Blade(18.0f);
    for (int i = 0; i < count; ++i)
    {
        ModelPart& part = b.Box("blade", glm::vec3(-0.5f), glm::vec3(0.5f), kWhite, 0.45f, 0.1f);
        part.shape = PartShape::Mesh;
        part.mesh = blade;
        part.position = {0.0f, 0.0f, 0.0f};
        part.size = glm::vec3(1.0f);
        part.rotation = {0.0f, 0.0f, 360.0f / static_cast<float>(count) * static_cast<float>(i)};
    }
    return model;
}

// A search radar's bar, turning about its foot, looking along -z
ModelAsset RadarBar()
{
    ModelAsset model;
    model.name = "outpost_radar_bar";
    PartBuilder b{model};
    b.Cylinder("turntable", {0.0f, 0.12f, 0.0f}, 0.9f, 0.24f, glm::vec3(0.0f), kSteel, 0.5f, 0.6f);
    b.Box("yoke", {-0.16f, 0.24f, -0.16f}, {0.16f, 1.3f, 0.3f}, kSteel, 0.5f, 0.6f);
    // The face, bent back at its ends
    constexpr int kAcross = 9;
    const auto bent = [](float a) { return 0.3f - 0.7f * a * a; };
    for (int i = 0; i < kAcross; ++i)
    {
        const float a = (static_cast<float>(i) - 0.5f * (kAcross - 1)) / (0.5f * (kAcross - 1));
        ModelPart& panel = b.Box("panel", {a * 2.6f - 0.32f, 0.5f, 0.3f - 0.7f * a * a}, {a * 2.6f + 0.32f, 2.1f, 0.36f - 0.7f * a * a}, kWhite, 0.55f, 0.2f);
        panel.rotation = {0.0f, glm::degrees(std::atan(0.54f * a)), 0.0f};
    }
    // Braced back to its yoke
    b.Box("back", {-0.16f, 0.9f, 0.2f}, {0.16f, 1.95f, 0.32f}, kSteel, 0.5f, 0.6f);
    for (const float s : {-1.0f, 1.0f})
    {
        const glm::vec3 from{s * 0.12f, 0.45f, 0.1f};
        const glm::vec3 to{s * 1.75f, 1.3f, bent(1.75f / 2.6f) + 0.05f};
        const glm::vec3 way = to - from;
        ModelPart& brace = b.Box("brace", glm::vec3(-0.05f, -0.05f, -0.5f), glm::vec3(0.05f, 0.05f, 0.5f), kSteel, 0.5f, 0.6f);
        brace.position = (from + to) * 0.5f;
        brace.size = {0.09f, 0.09f, glm::length(way)};
        brace.rotation = {glm::degrees(-std::asin(way.y / glm::length(way))), glm::degrees(std::atan2(way.x, way.z)), 0.0f};
    }
    b.Box("feed_arm", {-0.05f, 0.3f, -1.4f}, {0.05f, 0.4f, -0.16f}, kSteel, 0.5f, 0.6f);
    b.Box("feed", {-0.3f, 0.36f, -1.6f}, {0.3f, 0.74f, -1.3f}, kSteel * 0.7f, 0.6f, 0.3f);
    return model;
}
} // namespace

OutpostLife::Visit OutpostLife::At(uint32_t seed, size_t berth, int ships, double clock)
{
    Visit visit;
    if (ships <= 0)
    {
        return visit;
    }
    const uint32_t pad = Mixed(seed, static_cast<uint32_t>(berth) * 977u + 13u);
    // Down for most of a turn, then gone a while
    const double turn = 420.0 + 240.0 * Share(pad >> 3);
    const double now = std::max(clock, 0.0) + turn * (0.12 + 0.55 * Share(pad));
    const double which = std::floor(now / turn);
    const auto into = static_cast<float>(now - which * turn);
    const uint32_t this_one = Mixed(pad, static_cast<uint32_t>(which));
    visit.ship = static_cast<int>((pad + static_cast<uint32_t>(which)) % static_cast<uint32_t>(ships));
    const float leaves = static_cast<float>(turn) * (0.6f + 0.2f * Share(this_one >> 5)) - kLeaving;
    if (into < kComing)
    {
        visit.stage = Stage::Coming;
        visit.since = into;
    }
    else if (into < leaves)
    {
        visit.stage = Stage::Down;
        visit.since = into - kComing;
    }
    else if (into < leaves + kLeaving)
    {
        visit.stage = Stage::Leaving;
        visit.since = into - leaves;
    }
    else
    {
        visit.since = into - leaves - kLeaving;
    }
    return visit;
}

bool OutpostLife::Taken(uint32_t seed, size_t berth, size_t berths, bool abandoned, double clock)
{
    if (abandoned || berths < 2)
    {
        return false;
    }
    // Each kind of ship at one of them in turn (Build)
    const size_t ships = std::size(kShipKinds) / berths + (berth < std::size(kShipKinds) % berths ? 1 : 0);
    return At(seed, berth, static_cast<int>(ships), clock).stage != Stage::Away;
}

OutpostLife::Flight OutpostLife::FlightOf(const Visit& visit)
{
    Flight flight;
    if (visit.stage == Stage::Coming)
    {
        // In over the land slowing all the way, then straight down
        constexpr float kOver = 34.0f;
        constexpr float kHover = 30.0f;
        const float left = std::clamp(1.0f - visit.since / kOver, 0.0f, 1.0f);
        const float down = std::clamp((visit.since - kOver) / (kComing - kOver), 0.0f, 1.0f);
        flight.along = -1100.0f * std::pow(left, 2.4f);
        flight.high = kHover * (1.0f - Smoothed(down)) + 190.0f * std::pow(left, 1.7f);
        flight.pitch = 5.0f * Smoothed(left * 4.0f) * Smoothed((visit.since - 4.0f) / 8.0f);
        flight.drive = 0.75f * Smoothed((left - 0.15f) / 0.4f);
        flight.lift = Smoothed((visit.since - 14.0f) / 14.0f) * (1.0f - Smoothed((down - 0.94f) / 0.06f));
        flight.legs = Smoothed((visit.since - 22.0f) / 7.0f);
    }
    else if (visit.stage == Stage::Leaving)
    {
        constexpr float kSpool = 4.0f;
        constexpr float kUp = 16.0f;
        const float away = std::max(visit.since - kUp, 0.0f);
        flight.high = 45.0f * Smoothed((visit.since - kSpool) / (kUp + 2.0f - kSpool)) + 0.55f * away * away;
        flight.along = 2.6f * away * away;
        flight.pitch = 5.0f * Smoothed(away / 6.0f);
        flight.lift = Smoothed(visit.since / kSpool) * (1.0f - 0.85f * Smoothed(away / 9.0f));
        flight.drive = Smoothed((visit.since - kUp + 3.0f) / 6.0f);
        flight.legs = 1.0f - Smoothed((visit.since - 9.0f) / 6.0f);
    }
    return flight;
}

OutpostLife::Carry OutpostLife::CarryAt(size_t which, size_t carriers, size_t mats, double clock)
{
    Carry carry;
    if (mats < 2 || carriers == 0 || carriers >= mats)
    {
        carry.from = carry.to = which;
        return carry;
    }
    // One after another, the last first, each to the mat the one before it has left
    const double step = static_cast<double>(kCarryStand) + static_cast<double>(kCarryFlight);
    const double turn = step * static_cast<double>(carriers);
    const double now = std::max(clock, 0.0);
    const double round = std::floor(now / turn);
    const float since = static_cast<float>(now - round * turn - step * static_cast<double>(carriers - 1 - which)) - kCarryStand;
    const size_t stands = static_cast<size_t>(std::fmod(round, static_cast<double>(mats))) + which;
    const bool gone = since >= kCarryFlight;
    carry.from = (stands + (gone ? 1 : 0)) % mats;
    carry.since = gone || since < 0.0f ? -1.0f : since;
    carry.to = carry.since < 0.0f ? carry.from : (stands + 1) % mats;
    // Run up before it goes, and down again once it has landed
    const float landed = (gone ? since : since + static_cast<float>(turn)) - kCarryFlight;
    carry.fans = carry.since >= 0.0f ? 1.0f : std::max(gone ? 0.0f : Smoothed((since + 5.0f) / 5.0f), 1.0f - Smoothed(landed / 6.0f));
    return carry;
}

void OutpostLife::ShowCarriers(Scene& scene, double clock, bool hidden)
{
    const float dt = std::clamp(static_cast<float>(clock - m_clock), 0.0f, 0.1f);
    m_clock = clock;
    for (size_t i = 0; i < m_carriers.size(); ++i)
    {
        Carrier& carrier = m_carriers[i];
        const Carry carry = CarryAt(i, m_carriers.size(), m_mats.size(), clock);
        const glm::vec3 from = m_mats[carry.from];
        const glm::vec3 to = m_mats[carry.to];
        const glm::vec3 flat{to.x - from.x, 0.0f, to.z - from.z};
        const auto faces = [&](const glm::vec3& a, const glm::vec3& b) { return std::atan2(a.x - b.x, a.z - b.z); };
        // On a mat it faces the way it came
        const size_t before = (carry.from + m_mats.size() - 1) % m_mats.size();
        float yaw = m_mats.size() > 1 ? faces(m_mats[before], from) : 0.0f;
        glm::vec3 at = from;
        float lean = 0.0f;
        if (carry.since >= 0.0f)
        {
            constexpr float kUp = 8.0f;
            const float top = m_over[carry.from];
            const float up = Smoothed(carry.since / kUp);
            const float down = Smoothed((carry.since - kCarryFlight + kUp) / kUp);
            const float across = std::clamp((carry.since - kUp * 0.8f) / (kCarryFlight - kUp * 1.6f), 0.0f, 1.0f);
            at = from + flat * Smoothed(across);
            at.y = down > 0.0f ? glm::mix(top, to.y, down) : glm::mix(from.y, top, up);
            const float turn = std::remainder(faces(from, to) - yaw, glm::two_pi<float>());
            yaw += turn * Smoothed((carry.since - kUp * 0.35f) / (kUp * 0.65f));
            // Nose down as it gathers speed, up as it loses it
            lean = -glm::radians(9.0f) * std::sin(across * glm::two_pi<float>()) * std::min(glm::length(flat) / 60.0f, 1.0f);
        }
        carrier.at = at;
        carrier.fans = carry.fans;
        carrier.turned = std::fmod(carrier.turned + dt * 34.0f * carry.fans, glm::two_pi<float>());
        carrier.shown = !hidden;
        const glm::quat turned = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(lean, glm::vec3(1.0f, 0.0f, 0.0f));
        for (const Carrier::Bit& bit : carrier.bits)
        {
            if (Transform* transform = scene.GetTransform(bit.entity))
            {
                transform->position = at + turned * bit.pivot;
                transform->rotation = turned * glm::angleAxis(carrier.turned * bit.turns, glm::vec3(0.0f, 1.0f, 0.0f));
            }
            if (MeshRenderer* renderer = scene.GetMeshRenderer(bit.entity))
            {
                renderer->visible = !hidden;
            }
        }
    }
}

bool OutpostLife::NearestCarrier(const glm::vec3& ear, float& fans, glm::vec3& at) const
{
    float nearest = 1.0e9f;
    for (const Carrier& carrier : m_carriers)
    {
        const float far = glm::distance(carrier.at, ear);
        if (carrier.shown && carrier.fans > 0.01f && far < nearest)
        {
            nearest = far;
            fans = carrier.fans;
            at = carrier.at;
        }
    }
    return nearest < 1.0e9f;
}

float OutpostLife::CraneAt(uint32_t seed, float length, double clock)
{
    // From one stop to the next at a walk, then a while over it
    static constexpr float kStops[] = {0.0f, 0.62f, 0.3f, 1.0f, 0.48f, 0.8f, 0.15f};
    constexpr size_t kCount = std::size(kStops);
    constexpr float kPace = 0.6f;
    constexpr float kStand = 14.0f;
    const auto takes = [&](size_t k) { return std::abs(kStops[(k + 1) % kCount] - kStops[k]) * length / kPace; };
    double round = 0.0;
    for (size_t k = 0; k < kCount; ++k)
    {
        round += kStand + takes(k);
    }
    float into = static_cast<float>(std::fmod(clock + static_cast<double>(seed % 997u), round));
    for (size_t k = 0; k < kCount; ++k)
    {
        const float rolls = takes(k);
        if (into < kStand)
        {
            return kStops[k];
        }
        if (into < kStand + rolls)
        {
            return glm::mix(kStops[k], kStops[(k + 1) % kCount], glm::smoothstep(0.0f, 1.0f, (into - kStand) / rolls));
        }
        into -= kStand + rolls;
    }
    return kStops[0];
}

bool OutpostLife::NearestCrane(const glm::vec3& ear, float& pace, glm::vec3& at) const
{
    float nearest = 1.0e9f;
    for (const Crane& crane : m_cranes)
    {
        const float far = glm::distance(crane.at, ear);
        if (crane.shown && crane.pace > 0.01f && far < nearest)
        {
            nearest = far;
            pace = crane.pace;
            at = crane.at + glm::vec3(0.0f, 3.0f, 0.0f);
        }
    }
    return nearest < 1.0e9f;
}

void OutpostLife::ShowCranes(Scene& scene, PhysicsWorld& physics, double clock, bool hidden)
{
    for (size_t i = 0; i < m_cranes.size(); ++i)
    {
        Crane& crane = m_cranes[i];
        const float length = glm::distance(crane.lanes.from, crane.lanes.to);
        const uint32_t seed = m_seed + static_cast<uint32_t>(i) * 131u;
        const float t = CraneAt(seed, length, m_abandoned ? 0.0 : clock);
        const glm::vec3 at = glm::mix(crane.lanes.from, crane.lanes.to, t);
        crane.pace = m_abandoned ? 0.0f : std::min(std::abs(CraneAt(seed, length, clock + 0.25) - t) * length * 5.0f, 1.0f);
        if (at == crane.at && crane.shown == !hidden)
        {
            continue;
        }
        crane.at = at;
        crane.shown = !hidden;
        Transform where;
        where.position = at;
        where.rotation = glm::angleAxis(glm::radians(crane.lanes.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        for (const Entity part : crane.parts)
        {
            if (Transform* transform = scene.GetTransform(part))
            {
                *transform = where;
            }
            if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
            {
                renderer->visible = !hidden;
            }
        }
        physics.SetTransform(crane.body, where);
    }
}

void OutpostLife::Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const Outpost::Layout& layout, uint32_t seed, bool abandoned, const glm::vec3& origin,
                        const std::function<float(float, float)>& ground)
{
    Clear(scene, physics);
    m_built = true;
    m_seed = seed;
    for (const Outpost::Layout::Spinner& what : layout.spinners)
    {
        Turning turning;
        turning.what = what;
        const float x = origin.x + what.at.x;
        const float z = origin.z + what.at.y;
        const bool turbine = what.kind == Outpost::Layout::Spinner::Kind::Turbine;
        // A turbine's hub is out in front of its housing
        turning.at = {x, SitePlan::Foot(ground, {x, z}, what.reach) + what.high, z - (turbine ? 3.4f : 0.0f)};
        turning.prop.SetMerged(true);
        turning.prop.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(turbine ? Blades(what.blades) : RadarBar()), {turning.at, {1.0f, 0.0f, 0.0f, 0.0f}}, 0, "outpost_turning_");
        turning.prop.SetFarVisible(scene);
        m_turning.push_back(std::move(turning));
    }

    m_abandoned = abandoned;
    for (const Outpost::Layout::Crane& lanes : layout.cranes)
    {
        Crane crane;
        crane.lanes = lanes;
        crane.lanes.from += origin;
        crane.lanes.to += origin;
        for (size_t n = 0; const PropKit::Part& part : PropKit::Find("gantry"))
        {
            Material material = FacilityMap::PartMaterial(part.kind);
            material.surfaceOnThing = true;
            crane.parts.push_back(scene.CreateMeshEntity("outpost_crane", {}, meshes.Upload(part.mesh, "outpost_crane_" + std::to_string(n++)), material));
            if (MeshRenderer* renderer = scene.GetMeshRenderer(crane.parts.back()))
            {
                renderer->farVisible = true;
            }
        }
        // Its legs, and the beams between them near the ground
        MeshData legs;
        for (const float side : {-9.0f, 9.0f})
        {
            for (const float end : {-4.5f, 4.5f})
            {
                legs.Append(Primitives::Box({0.72f, 11.0f, 0.72f}), glm::translate(glm::mat4(1.0f), {side, 5.5f, end}));
            }
            legs.Append(Primitives::Box({0.72f, 1.5f, 11.4f}), glm::translate(glm::mat4(1.0f), {side, 0.77f, 0.0f}));
        }
        Transform where;
        where.position = crane.lanes.from;
        where.rotation = glm::angleAxis(glm::radians(lanes.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        crane.body = physics.CreateMeshBody(legs, where);
        PRED_LOG_INFO(Gameplay, "Outpost crane from {:.0f} {:.0f} to {:.0f} {:.0f}", crane.lanes.from.x, crane.lanes.from.z, crane.lanes.to.x, crane.lanes.to.z);
        m_cranes.push_back(std::move(crane));
    }

    // What carries cargo between the roofs, a mat left free for the next to go to
    m_mats.clear();
    for (const glm::vec3& mat : layout.mats)
    {
        m_mats.push_back(origin + mat);
    }
    m_over.clear();
    for (size_t k = 0; k < m_mats.size(); ++k)
    {
        const glm::vec3 a = m_mats[k];
        const glm::vec3 b = m_mats[(k + 1) % m_mats.size()];
        const glm::vec3 way{b.x - a.x, 0.0f, b.z - a.z};
        const float length = std::max(glm::length(way), 0.1f);
        const glm::vec3 side = glm::vec3(-way.z, 0.0f, way.x) / length;
        float high = std::max(a.y, b.y) + 5.0f;
        for (float t = 0.0f; t <= length; t += 2.5f)
        {
            for (const float out : {-3.0f, 0.0f, 3.0f})
            {
                const glm::vec3 over = glm::vec3(a.x, std::max(a.y, b.y) + 90.0f, a.z) + way * (t / length) + side * out;
                if (const RayHit hit = physics.RayCastStatic(over, {0.0f, -1.0f, 0.0f}, 90.0f))
                {
                    high = std::max(high, over.y - hit.distance);
                }
            }
        }
        m_over.push_back(high + 7.0f);
    }
    for (size_t i = 0; !abandoned && i < std::min<size_t>(m_mats.size() < 2 ? m_mats.size() : m_mats.size() - 1, 3); ++i)
    {
        Carrier carrier;
        for (size_t n = 0; const PropKit::Part& part : PropKit::Find("vehicle_lifter"))
        {
            MeshData mesh;
            mesh.Append(part.mesh, glm::translate(glm::mat4(1.0f), -part.pivot));
            Material material = FacilityMap::PartMaterial(part.kind);
            material.surfaceOnThing = true;
            Carrier::Bit bit;
            bit.entity = scene.CreateMeshEntity("outpost_carrier", {}, meshes.Upload(mesh, "outpost_carrier_" + std::to_string(n++)), material);
            bit.pivot = part.pivot;
            // Two one way and two the other
            bit.turns = part.moves.empty() ? 0.0f : part.moves == "fan_0" || part.moves == "fan_3" ? 1.0f : -1.0f;
            if (MeshRenderer* renderer = scene.GetMeshRenderer(bit.entity))
            {
                renderer->farVisible = part.moves.empty();
            }
            carrier.bits.push_back(bit);
        }
        m_carriers.push_back(std::move(carrier));
    }

    // The ships that call here: each kind at the one pad, where it fits
    m_berths = layout.berths;
    m_uses.assign(m_berths.size(), {});
    for (Outpost::Layout::Berth& berth : m_berths)
    {
        berth.at += origin;
    }
    if (abandoned || m_berths.size() < 2)
    {
        return;
    }
    std::vector<const ShipKind*> kinds;
    for (const ShipKind& kind : kShipKinds)
    {
        kinds.push_back(&kind);
    }
    std::reverse(kinds.begin(), kinds.end()); // the biggest first
    for (const ShipKind* kind : kinds)
    {
        const uint32_t h = Mixed(seed, static_cast<uint32_t>(kind - kShipKinds) + 71u);
        const Livery& livery = kLiveries[h % std::size(kLiveries)];
        ShipHullLook look;
        look.primary = livery.primary;
        look.secondary = livery.secondary;
        look.accent = livery.accent;
        const ModelAsset whole = ShipMap::VisitorHull(*kind, look);
        ModelAsset hull;
        ModelAsset jets;
        hull.name = std::string("visitor_") + kind->id;
        jets.name = hull.name + "_jets";
        glm::vec3 lo{1.0e9f};
        glm::vec3 hi{-1.0e9f};
        for (const ModelPart& part : whole.parts)
        {
            if (part.name.find("lettering") != std::string::npos || part.name.rfind("solid_", 0) == 0 || !part.visible)
            {
                continue; // The crew's own name is on it
            }
            (Glows(part.name) ? jets : hull).parts.push_back(part);
            const glm::mat4 at = whole.PartMatrixAt(part, nullptr, 0.0f);
            for (const MeshVertex& vertex : whole.BuildPartMesh(part).vertices)
            {
                const glm::vec3 p = glm::vec3(at * glm::vec4(vertex.position, 1.0f));
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
        }
        // The pad with the fewest, by which it is and not who stands there
        std::vector<size_t> pads(m_berths.size());
        for (size_t b = 0; b < m_berths.size(); ++b)
        {
            pads[m_berths[b].index] = b;
        }
        const size_t best = *std::min_element(pads.begin(), pads.end(), [&](size_t a, size_t b) { return m_uses[a].size() < m_uses[b].size(); });
        Ship ship;
        ship.berth = best;
        ship.lo = lo;
        ship.hi = hi;
        ship.middle = {(lo.x + hi.x) * 0.5f, 0.0f, (lo.z + hi.z) * 0.5f};
        const CinePose home{m_berths[best].at, {1.0f, 0.0f, 0.0f, 0.0f}};
        ship.hull.SetMerged(true);
        ship.legs.SetMerged(true);
        MeshData shell;
        for (const ModelPart& part : hull.parts)
        {
            if (part.name.rfind("fx_", 0) != 0)
            {
                shell.Append(hull.BuildPartMesh(part), hull.PartMatrixAt(part, nullptr, 0.0f));
            }
        }
        ModelAsset legs = ShipMap::VisitorLegs(*kind, look);
        legs.name = hull.name + "_legs";
        for (const ModelPart& part : legs.parts)
        {
            shell.Append(legs.BuildPartMesh(part), legs.PartMatrixAt(part, nullptr, 0.0f));
        }
        ship.hull.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(hull)), home, 0, "outpost_visitor_");
        ship.jets.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(jets)), home, 0, "outpost_visitor_jet_");
        ship.legs.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(legs)), home, 0, "outpost_visitor_leg_");
        for (VehicleProp* prop : {&ship.hull, &ship.jets, &ship.legs})
        {
            prop->SetFarVisible(scene);
        }
        // Kept far under the ground until it stands there
        Transform away;
        away.position = {home.position.x, home.position.y - 2000.0f, home.position.z};
        ship.body = physics.CreateMeshBody(shell, away);
        m_uses[best].push_back(m_ships.size());
        m_ships.push_back(std::move(ship));
    }
    for (size_t b = 1; b < m_berths.size(); ++b)
    {
        PRED_LOG_INFO(Gameplay, "Outpost pad at {:.0f} {:.0f}: {} of the ships that call here use it", m_berths[b].at.x, m_berths[b].at.z, m_uses[b].size());
    }
}

void OutpostLife::Clear(Scene& scene, PhysicsWorld& physics)
{
    for (Ship& ship : m_ships)
    {
        ship.hull.Clear(scene, nullptr);
        ship.jets.Clear(scene, nullptr);
        ship.legs.Clear(scene, nullptr);
        physics.DestroyBody(ship.body);
    }
    for (Turning& turning : m_turning)
    {
        turning.prop.Clear(scene, nullptr);
    }
    for (const Carrier& carrier : m_carriers)
    {
        for (const Carrier::Bit& bit : carrier.bits)
        {
            scene.Destroy(bit.entity);
        }
    }
    m_carriers.clear();
    for (const Crane& crane : m_cranes)
    {
        for (const Entity part : crane.parts)
        {
            scene.Destroy(part);
        }
        physics.DestroyBody(crane.body);
    }
    m_cranes.clear();
    m_mats.clear();
    m_ships.clear();
    m_turning.clear();
    m_berths.clear();
    m_uses.clear();
    m_blasts.clear();
    m_built = false;
}

void OutpostLife::Update(Scene& scene, PhysicsWorld& physics, double clock, const glm::vec3& eye, bool hidden)
{
    if (!m_built)
    {
        return;
    }
    for (Turning& turning : m_turning)
    {
        turning.prop.SetHidden(scene, hidden);
        const float round = glm::radians(turning.what.turn + static_cast<float>(std::fmod(clock * static_cast<double>(turning.what.speed), 360.0)));
        const bool turbine = turning.what.kind == Outpost::Layout::Spinner::Kind::Turbine;
        const glm::quat faces = glm::angleAxis(glm::radians(turning.what.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        turning.prop.Show(scene, {turning.at, faces * glm::angleAxis(round, turbine ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f))});
    }
    ShowCarriers(scene, clock, hidden);
    ShowCranes(scene, physics, clock, hidden);
    m_blasts.clear();
    for (size_t b = 0; b < m_uses.size(); ++b)
    {
        const Visit visit = At(m_seed, m_berths[b].index, b == 0 ? 0 : static_cast<int>(m_uses[b].size()), clock);
        for (size_t k = 0; k < m_uses[b].size(); ++k)
        {
            Ship& ship = m_ships[m_uses[b][k]];
            const bool here = static_cast<int>(k) == visit.ship && visit.stage != Stage::Away;
            ship.shown = here && !hidden;
            for (VehicleProp* prop : {&ship.hull, &ship.jets, &ship.legs})
            {
                prop->SetHidden(scene, !ship.shown);
            }
            const Outpost::Layout::Berth& berth = m_berths[b];
            const Flight flight = here ? FlightOf(visit) : Flight{};
            const glm::quat turned = glm::angleAxis(glm::radians(flight.pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::vec3 stands{berth.at.x, berth.at.y - KestrelStation::kSlabTop, berth.at.z};
            const CinePose pose{stands + glm::vec3(0.0f, flight.high, -flight.along) - turned * ship.middle, turned};
            ship.drive = here ? flight.drive : 0.0f;
            ship.lift = here ? flight.lift : 0.0f;
            ship.at = pose.Apply(ship.middle);
            if (here)
            {
                ship.hull.Show(scene, pose);
                ship.jets.Show(scene, pose);
                // Its legs drawn up into it
                CinePose legs = pose;
                legs.position += turned * glm::vec3(0.0f, 1.6f * (1.0f - flight.legs), 0.0f);
                ship.legs.SetHidden(scene, !ship.shown || flight.legs <= 0.01f);
                ship.legs.Show(scene, legs);
                Exhaust::Light(scene, ship.jets, "fx_engine_glow", ship.drive);
                Exhaust::Light(scene, ship.jets, "fx_lift_glow", ship.lift);
                if (ship.shown && ship.lift > 0.05f && flight.high < 24.0f)
                {
                    for (const Exhaust::Jet& jet : Exhaust::Jets(scene, ship.jets, "fx_lift_glow", {0.0f, -1.0f, 0.0f}))
                    {
                        m_blasts.push_back({{jet.at.x, berth.at.y, jet.at.z}, ship.lift * (1.0f - flight.high / 24.0f)});
                    }
                }
            }
            // Solid once it is down, and not round somebody stood under it
            bool solid = here && visit.stage == Stage::Down;
            if (solid && !ship.solid)
            {
                const glm::vec3 local = glm::inverse(turned) * (eye - pose.position);
                solid = local.x < ship.lo.x - 1.0f || local.x > ship.hi.x + 1.0f || local.z < ship.lo.z - 1.0f || local.z > ship.hi.z + 1.0f || local.y > ship.hi.y + 2.0f;
            }
            if (solid != ship.solid)
            {
                ship.solid = solid;
                Transform where;
                where.position = solid ? pose.position : pose.position - glm::vec3(0.0f, 2000.0f, 0.0f);
                where.rotation = turned;
                physics.SetTransform(ship.body, where);
            }
        }
    }
}

void OutpostLife::Plumes(const Scene& scene, double seconds, const glm::vec3& smoke, std::vector<Sprite>& sprites) const
{
    Exhaust::Look look;
    look.air = 0.8f;
    look.smoke = smoke;
    for (const Ship& ship : m_ships)
    {
        if (!ship.shown)
        {
            continue;
        }
        if (ship.drive > 0.02f)
        {
            for (const Exhaust::Jet& jet : Exhaust::Jets(scene, ship.jets, "fx_engine_glow", {0.0f, 0.0f, 1.0f}))
            {
                Exhaust::Plume(jet, look, ship.drive, seconds, sprites);
            }
        }
        if (ship.lift > 0.02f)
        {
            for (const Exhaust::Jet& jet : Exhaust::Jets(scene, ship.jets, "fx_lift_glow", {0.0f, -1.0f, 0.0f}))
            {
                Exhaust::Plume(jet, look, ship.lift, seconds, sprites);
            }
        }
    }
}

bool OutpostLife::Skip(bool leaving, double clock, double before, double& shift) const
{
    for (size_t b = 1; b < m_uses.size(); ++b)
    {
        const int ships = static_cast<int>(m_uses[b].size());
        for (double on = 0.5; ships > 0 && on < 2000.0; on += 0.5)
        {
            const Visit visit = At(m_seed, m_berths[b].index, ships, clock + on);
            if (visit.stage == (leaving ? Stage::Leaving : Stage::Coming) && visit.since < 0.5f)
            {
                shift = on - before;
                return true;
            }
        }
    }
    return false;
}

bool OutpostLife::Loudest(const glm::vec3& ear, float& burn, glm::vec3& at) const
{
    float most = 0.0f;
    for (const Ship& ship : m_ships)
    {
        const float force = std::max(ship.drive, ship.lift);
        const float heard = force / (40.0f + glm::distance(ear, ship.at));
        if (ship.shown && force > 0.02f && heard > most)
        {
            most = heard;
            burn = force;
            at = ship.at;
        }
    }
    return most > 0.0f;
}
} // namespace pred
