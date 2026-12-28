#include "Game/Creature/Giant.h"
#include "Game/Creature/GiantShape.h"
#include "Game/Creature/CreatureEyes.h"

#include "Engine/Core/Math.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/MeshSimplify.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/Sdf.h"
#include "Engine/Render/SurfaceNets.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/CreatureTraits.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/intersect.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace pred
{
namespace
{
constexpr float kTau = glm::two_pi<float>();

// The pieces of a giant's body as sculpted, in the order they are, kept by its kind and seed
using Pieces = std::vector<MeshData>;
using GiantKey = std::pair<GiantKind, uint32_t>;
std::mutex g_piecesLock;
std::map<GiantKey, std::shared_ptr<const Pieces>> g_pieces;
// What the giant being made on this thread takes them from, or puts them in
thread_local Pieces* t_into = nullptr;
thread_local const Pieces* t_from = nullptr;
thread_local size_t t_next = 0;

template <typename Make>
MeshData Sculpted(const Make& make)
{
    if (t_from != nullptr && t_next < t_from->size())
    {
        return (*t_from)[t_next++];
    }
    MeshData made = make();
    if (t_into != nullptr)
    {
        t_into->push_back(made);
    }
    return made;
}

glm::quat Yawed(float yaw)
{
    return glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
}

float Flat(const glm::vec3& a, const glm::vec3& b)
{
    return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
}

glm::vec3 Unit(const glm::vec3& v, const glm::vec3& otherwise)
{
    const float length = glm::length(v);
    return length > 1.0e-4f ? v / length : otherwise;
}

float Wrap(float angle)
{
    return std::remainder(angle, kTau);
}

glm::mat4 Unscaled(const glm::mat4& m)
{
    glm::mat4 out = m;
    for (int c = 0; c < 3; ++c)
    {
        const float length = glm::length(glm::vec3(m[c]));
        if (length > 1e-6f)
        {
            out[c] = m[c] / length;
        }
    }
    return out;
}

// Where a ray from `inside` out along `way` leaves a shape
glm::vec3 OnSkin(const std::function<float(const glm::vec3&)>& field, const glm::vec3& inside, const glm::vec3& way, float most)
{
    const glm::vec3 dir = glm::normalize(way);
    float t = 0.0f;
    for (int i = 0; i < 64 && t < most; ++i)
    {
        const float d = field(inside + dir * t);
        if (d > -0.01f)
        {
            break;
        }
        t += std::max(-d * 0.8f, most / 200.0f);
    }
    return inside + dir * t;
}

glm::vec3 BeadFacing(const glm::vec4& bead, float sideways)
{
    return glm::normalize(glm::vec3((bead.x < 0.0f ? -1.0f : 1.0f) * sideways, 0.12f, -(1.0f - sideways * 0.6f)));
}

constexpr int kStrandRing = 24;
// The organ its light comes from, against the size of the light
constexpr float kOrgan = 0.46f;
// Frames of its curve to each link

constexpr int kBeadRings = 24;
constexpr int kBeadAround = 64;

// A bead's colour at u round it and v down it: lit over most of its front, as a creature's, the white of it dull and veined
uint32_t BeadColour(const glm::vec3& facing, float u, float v, float pupil, float swell, float film)
{
    const glm::vec3 n{std::sin(v) * std::cos(u), std::cos(v), std::sin(v) * std::sin(u)};
    glm::vec3 right = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), facing);
    right = glm::length(right) > 1e-4f ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 up = glm::normalize(glm::cross(facing, right));
    const float front = glm::dot(n, facing);
    const float iris = front > 0.12f ? EyeGlowLevel(glm::dot(n, right) / 0.92f, glm::dot(n, up) / 0.92f, pupil, swell, film) * glm::smoothstep(0.12f, 0.55f, front) : 0.0f;
    const float vein = std::abs(std::sin(u * 9.0f + 2.5f * std::sin(v * 7.0f)) * std::sin(v * 11.0f + 1.7f * std::sin(u * 5.0f)));
    const float white = 0.02f * (0.45f + 0.55f * glm::smoothstep(0.02f, 0.3f, vein)) * glm::smoothstep(0.75f, 0.35f, front);
    const auto level = static_cast<uint32_t>(std::max(iris, white) * 255.0f + 0.5f);
    return level | (level << 8) | (level << 16) | (255u << 24);
}

Eyelids::Eye LiddedEye(const glm::vec3& middle, const glm::vec3& facing, float size)
{
    const glm::vec3 across = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), facing));
    return {middle, facing, across, glm::normalize(glm::cross(facing, across)), size};
}

MeshData EyeBeads(const std::vector<glm::vec4>& beads, float sideways)
{
    MeshData mesh;
    for (const glm::vec4& bead : beads)
    {
        const int rings = kBeadRings;
        const int around = kBeadAround;
        const glm::vec3 facing = BeadFacing(bead, sideways);
        const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        for (int j = 0; j <= rings; ++j)
        {
            const float v = static_cast<float>(j) / rings * glm::pi<float>();
            for (int i = 0; i <= around; ++i)
            {
                const float u = static_cast<float>(i) / around * kTau;
                const glm::vec3 n{std::sin(v) * std::cos(u), std::cos(v), std::sin(v) * std::sin(u)};
                MeshVertex vertex;
                vertex.position = glm::vec3(bead) + n * bead.w;
                vertex.normal = n;
                vertex.color = BeadColour(facing, u, v, 0.13f, 0.0f, 0.0f);
                mesh.vertices.push_back(vertex);
            }
        }
        for (int j = 0; j < rings; ++j)
        {
            for (int i = 0; i < around; ++i)
            {
                const uint32_t a = first + static_cast<uint32_t>(j * (around + 1) + i);
                const uint32_t b = a + static_cast<uint32_t>(around + 1);
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
            }
        }
    }
    return mesh;
}

// Small spheres
MeshData Beads(const std::vector<glm::vec4>& beads)
{
    MeshData mesh;
    for (const glm::vec4& bead : beads)
    {
        const int rings = 6;
        const int around = 8;
        const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        for (int j = 0; j <= rings; ++j)
        {
            const float v = static_cast<float>(j) / rings * glm::pi<float>();
            for (int i = 0; i <= around; ++i)
            {
                const float u = static_cast<float>(i) / around * kTau;
                const glm::vec3 n{std::sin(v) * std::cos(u), std::cos(v), std::sin(v) * std::sin(u)};
                MeshVertex vertex;
                vertex.position = glm::vec3(bead) + n * bead.w;
                vertex.normal = n;
                vertex.color = 0xffffffffu;
                mesh.vertices.push_back(vertex);
            }
        }
        for (int j = 0; j < rings; ++j)
        {
            for (int i = 0; i < around; ++i)
            {
                const uint32_t a = first + static_cast<uint32_t>(j * (around + 1) + i);
                const uint32_t b = a + static_cast<uint32_t>(around + 1);
                // Wound to face out
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
            }
        }
    }
    return mesh;
}

// A box's distance, its edges rounded by r
float RoundedBox(const glm::vec3& p, const glm::vec3& half, float r)
{
    const glm::vec3 q = glm::abs(p) - half + glm::vec3(r);
    return glm::length(glm::max(q, glm::vec3(0.0f))) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f) - r;
}

// A frame at a point of a body going along `back`
glm::mat4 Frame(const glm::vec3& at, const glm::vec3& back)
{
    const glm::vec3 z = glm::normalize(back);
    glm::vec3 x = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), z);
    x = glm::length(x) > 1e-4f ? glm::normalize(x) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 y = glm::cross(z, x);
    glm::mat4 m(1.0f);
    m[0] = glm::vec4(x, 0.0f);
    m[1] = glm::vec4(y, 0.0f);
    m[2] = glm::vec4(z, 0.0f);
    m[3] = glm::vec4(at, 1.0f);
    return m;
}

} // namespace

const char* Giant::ModeName(Mode mode)
{
    switch (mode)
    {
    case Mode::Roam: return "roam";
    case Mode::Notice: return "notice";
    case Mode::Approach: return "approach";
    case Mode::Hunt: return "hunt";
    case Mode::Strike: return "strike";
    case Mode::Linger: return "linger";
    case Mode::Hold: return "hold";
    case Mode::Feel: return "feel";
    case Mode::Dead: return "dead";
    case Mode::Count: break;
    }
    return "?";
}

namespace
{
SeededRandom SwimmerStream(uint32_t seed)
{
    return SeededRandom(static_cast<uint64_t>(seed) * 6364136223846793005ull + 1442695040888963407ull);
}

Giant::Form FormOf(SeededRandom& random)
{
    constexpr int kMany = static_cast<int>(Giant::Form::Count);
    return static_cast<Giant::Form>(std::min(static_cast<int>(random.Unit() * static_cast<float>(kMany)), kMany - 1));
}

constexpr std::array<const char*, static_cast<size_t>(Giant::Form::Count)> kFormWords{"serpent", "eel", "armoured", "barbed", "dragon", "starved",
                                                                                                    "gulper", "ribbon", "broad"};
} // namespace

std::string Giant::ShapeOf(GiantKind kind, uint32_t seed)
{
    if (kind == GiantKind::Walker)
    {
        return GiantTrunk::Name(GiantTrunk(seed, 30.0f).What());
    }
    SeededRandom random = SwimmerStream(seed);
    return kFormWords[static_cast<size_t>(FormOf(random))];
}

void Giant::SetSettled(float settled)
{
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_skinEntity))
    {
        renderer->material.weathering = settled;
    }
}

std::vector<std::string> Giant::Shapes(GiantKind kind)
{
    if (kind == GiantKind::Swimmer)
    {
        return {kFormWords.begin(), kFormWords.end()};
    }
    std::vector<std::string> all;
    for (int k = 0; k < static_cast<int>(GiantTrunk::Kind::Count); ++k)
    {
        all.emplace_back(GiantTrunk::Name(static_cast<GiantTrunk::Kind>(k)));
    }
    return all;
}

bool Giant::IsShape(const std::string& word)
{
    const auto among = [&](GiantKind kind)
    {
        const std::vector<std::string> all = Shapes(kind);
        return std::find(all.begin(), all.end(), word) != all.end();
    };
    return among(GiantKind::Walker) || among(GiantKind::Swimmer);
}

const char* Giant::FormName(Form form)
{
    switch (form)
    {
    case Form::Serpent: return "sea serpent";
    case Form::Eel: return "eel";
    case Form::Armoured: return "armoured serpent";
    case Form::Barbed: return "barbed serpent";
    case Form::Dragon: return "sea dragon";
    case Form::Starved: return "starved serpent";
    case Form::Gulper: return "gulper";
    case Form::Ribbon: return "ribbon serpent";
    case Form::Broad: return "broad-bodied serpent";
    case Form::Count: break;
    }
    return "?";
}

const char* Giant::WayName(Way way)
{
    switch (way)
    {
    case Way::Stalker: return "comes round behind";
    case Way::Coiler: return "lays itself round them";
    case Way::Lier: return "lies in the silt";
    case Way::Riser: return "comes up from under";
    case Way::Count: break;
    }
    return "?";
}

Giant::Giant(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, GiantKind kind, uint32_t seed, const glm::vec3& at, float yaw)
    : m_scene(scene), m_meshes(meshes), m_physics(physics), m_kind(kind), m_seed(seed), m_look(CreatureAnatomy::FromSeed(seed)),
      m_position(at), m_yaw(yaw)
{
    const auto started = std::chrono::steady_clock::now();
    std::shared_ptr<const Pieces> ready;
    if (t_into == nullptr)
    {
        const std::lock_guard<std::mutex> guard(g_piecesLock);
        if (const auto found = g_pieces.find({kind, seed}); found != g_pieces.end())
        {
            ready = found->second;
        }
    }
    t_from = ready.get();
    t_next = 0;
    m_searches = kind == GiantKind::Walker && ((seed * 3266489917u) >> 24) % 100u < 45u;
    if (kind == GiantKind::Walker)
    {
        BuildWalker(meshes);
    }
    else
    {
        BuildSwimmer(meshes);
    }
    t_from = nullptr;
    if (t_into != nullptr)
    {
        return;
    }
    m_lookAt = at + Yawed(yaw) * glm::vec3(0.0f, 0.0f, -50.0f);
    m_roamTo = at;
    m_holdPoint = at;
    // Up at the surface rarely
    m_nextSurfaceAt = 300.0f + static_cast<float>(seed % 240u);
    const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count();
    PRED_LOG_INFO(AI, "Giant made in {:.0f} ms: {}", ms, Describe());
}

std::future<void> Giant::MakeAhead(GiantKind kind, uint32_t seed)
{
    return std::async(std::launch::async,
                      [kind, seed]
                      {
                          {
                              const std::lock_guard<std::mutex> guard(g_piecesLock);
                              if (g_pieces.contains({kind, seed}))
                              {
                                  return;
                              }
                          }
                          // Made as far as its shape, in a world of its own that nothing is put in
                          Scene scene;
                          MeshLibrary meshes;
                          PhysicsWorld physics;
                          auto pieces = std::make_shared<Pieces>();
                          t_into = pieces.get();
                          {
                              const Giant shape(scene, meshes, physics, kind, seed, glm::vec3(0.0f), 0.0f);
                          }
                          t_into = nullptr;
                          const std::lock_guard<std::mutex> guard(g_piecesLock);
                          while (g_pieces.size() > 2)
                          {
                              g_pieces.erase(g_pieces.begin());
                          }
                          g_pieces[{kind, seed}] = pieces;
                      });
}

bool Giant::Ready(GiantKind kind, uint32_t seed)
{
    static GiantKey asked{};
    static std::future<void> making;
    const auto done = [&] { return making.valid() && making.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
    if (making.valid() && asked == GiantKey{kind, seed})
    {
        return done();
    }
    if (!making.valid() || done())
    {
        asked = {kind, seed};
        making = MakeAhead(kind, seed);
    }
    return false;
}

Giant::~Giant()
{
    m_limp.Stop(m_physics);
    for (Lamp& lamp : m_lamps)
    {
        m_scene.Destroy(lamp.entity);
    }
    for (Entity* entity : {&m_skinEntity, &m_glowEntity, &m_eyeEntity, &m_lidEntity, &m_strandEntity})
    {
        if (entity->IsValid())
        {
            m_scene.Destroy(*entity);
            *entity = Entity{};
        }
    }
    for (const BoneBox& box : m_boxes)
    {
        m_physics.DestroyBody(box.body);
        if (box.solid.IsValid())
        {
            m_physics.DestroyBody(box.solid);
        }
    }
    for (const MeshHandle mesh : {m_skinMesh, m_glowMesh, m_eyeMesh, m_lidMesh, m_strandMesh, m_lampMesh})
    {
        if (mesh.IsValid())
        {
            m_meshes.Release(mesh);
        }
    }
}

std::string Giant::Describe() const
{
    char line[512];
    if (m_kind == GiantKind::Walker)
    {
        std::snprintf(line, sizeof(line), "a strider, %s, %.0f m tall on %d legs%s; %s, %s%s (%.0f of %.0f health)", m_build, m_bodyHeight, static_cast<int>(m_legs.size()),
                      Arms() == 0 ? "" : (", " + std::to_string(Arms()) + (Arms() == 1 ? " strand hanging" : " strands hanging")).c_str(), ColourFamilyName(m_look.family),
                      SkinPatternName(m_look.pattern), m_glowMesh.IsValid() ? ", glowing" : "", m_health, m_maxHealth);
    }
    else
    {
        std::snprintf(line, sizeof(line), "a leviathan %.0f m long, %s %s; %s, %s%s; %s (%.0f of %.0f health)", m_size, m_form == Form::Armoured || m_form == Form::Eel ? "an" : "a", FormName(m_form), ColourFamilyName(m_look.family),
                      SkinPatternName(m_look.pattern), m_glowMesh.IsValid() ? ", glowing" : "", WayName(m_way), m_health, m_maxHealth);
    }
    return line;
}

void Giant::MakeBeads(const std::vector<glm::vec4>& beads, float sideways)
{
    m_eyeRest = EyeBeads(beads, sideways);
    m_eyeStill = m_eyeRest.vertices;
    const size_t each = beads.empty() ? 0 : m_eyeStill.size() / beads.size();
    m_beads.clear();
    for (size_t k = 0; k < beads.size(); ++k)
    {
        m_beads.push_back({glm::vec3(beads[k]), BeadFacing(beads[k], sideways), k * each, each});
    }
    m_eyeRandom = m_seed * 2654435761u + 77u;
}

void Giant::MakeLids(const MeshData& skin)
{
    m_lidRest = MeshData{};
    for (size_t e = 0; e < m_beads.size(); ++e)
    {
        Bead& bead = m_beads[e];
        Eyelids::Add(m_lidRest, [&](float back, float round) { return LidColour(m_look, back, round); });
        const Eyelids::Eye eye = LiddedEye(bead.centre, bead.facing, glm::distance(m_eyeStill[bead.first].position, bead.centre));
        bead.rim = Eyelids::PlainRim(eye);
        // The skin near it
        std::vector<std::array<glm::vec3, 3>> near_;
        for (size_t k = 0; k + 2 < skin.indices.size(); k += 3)
        {
            const std::array<glm::vec3, 3> corners{skin.vertices[skin.indices[k]].position, skin.vertices[skin.indices[k + 1]].position, skin.vertices[skin.indices[k + 2]].position};
            const auto close = [&](const glm::vec3& p) { return glm::distance(p, eye.middle) < eye.size * 5.0f; };
            if (close(corners[0]) || close(corners[1]) || close(corners[2]))
            {
                near_.push_back(corners);
            }
        }
        const auto toSkin = [&](const glm::vec3& from, const glm::vec3& way)
        {
            float nearest = eye.size * 3.2f;
            for (const std::array<glm::vec3, 3>& t : near_)
            {
                glm::vec2 on;
                float far = 0.0f;
                if (glm::intersectRayTriangle(from, way, t[0], t[1], t[2], on, far) && far > 0.0f)
                {
                    nearest = std::min(nearest, far);
                }
            }
            return nearest;
        };
        for (int i = 0; i <= Eyelids::kAround; ++i)
        {
            // Level with the front of the eye where there is skin to meet, or as far back as it takes
            const glm::vec3 way = Eyelids::Way(eye, i);
            for (const float ahead : {0.45f, 0.15f, -0.2f, -0.55f, -0.9f})
            {
                const glm::vec3 from = eye.facing * (eye.size * ahead);
                const float far = toSkin(eye.middle + from, way);
                if (far < eye.size * 3.1f)
                {
                    bead.rim[static_cast<size_t>(i)] = from + way * (far + eye.size * 0.25f);
                    break;
                }
            }
        }
        // No jumps in it from one place to the next
        for (int pass = 0; pass < 3; ++pass)
        {
            const Eyelids::Rim was = bead.rim;
            for (int i = 0; i < Eyelids::kAround; ++i)
            {
                const auto beside = [&](int k) { return was[static_cast<size_t>((k + Eyelids::kAround) % Eyelids::kAround)]; };
                bead.rim[static_cast<size_t>(i)] = beside(i) * 0.5f + (beside(i - 1) + beside(i + 1)) * 0.25f;
            }
            bead.rim[Eyelids::kAround] = bead.rim[0];
        }
        PoseLids(e);
    }
}

void Giant::PoseLids(size_t eye)
{
    const Bead& bead = m_beads[eye];
    const Eyelids::Eye lidded = LiddedEye(bead.centre, bead.facing, glm::distance(m_eyeStill[bead.first].position, bead.centre));
    const float lift = std::asin(std::clamp(glm::dot(bead.turn * bead.facing, lidded.above), -1.0f, 1.0f));
    Eyelids::Pose(&m_lidRest.vertices[eye * Eyelids::kVertices], lidded, bead.rim, bead.closed, lift);
}

// Its eyes on what it is looking at, in small quick moves as eyes go
void Giant::TurnEyes(float time, float dt)
{
    if (m_beads.empty())
    {
        return;
    }
    const auto random = [this]
    {
        m_eyeRandom = m_eyeRandom * 1664525u + 1013904223u;
        return static_cast<float>(m_eyeRandom >> 8) / static_cast<float>(1u << 24);
    };
    const bool dead = Dead();
    const bool lying = m_kind == GiantKind::Swimmer && m_lieEase > 0.5f;
    const bool after = m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold;
    const bool minding = after || m_mode == Mode::Notice || m_mode == Mode::Approach || m_mode == Mode::Linger;
    if (m_mode != m_eyeMode)
    {
        // Something new to it
        m_startle = m_mode == Mode::Notice || (m_eyeMode == Mode::Roam && minding) ? 1.0f : m_startle;
        m_eyeMode = m_mode;
    }
    m_startle = std::max(m_startle - dt / 1.4f, 0.0f);
    if (!dead)
    {
        if (time >= m_glanceAt)
        {
            const float wide = after ? 0.05f : minding ? 0.12f : 0.75f;
            m_glance = glm::normalize(glm::vec3((random() - 0.5f) * 2.0f * wide, (random() - 0.5f) * wide, -1.0f));
            m_glanceAt = time + (random() < 0.3f ? 0.14f + 0.16f * random() : minding ? 0.35f + 1.2f * random() : 0.6f + 2.4f * random());
        }
        if (time >= m_blinkAt)
        {
            m_blink = m_blinkAt > 0.0f ? 1.0f : 0.0f;
            m_blinkAt = time + (random() < 0.15f ? 0.8f : (after ? 7.0f : 3.5f) + 5.0f * random());
        }
        if (time >= m_filmAt)
        {
            m_film = m_filmAt > 0.0f && !lying ? 1.0f : 0.0f;
            m_filmAt = time + 5.0f + 9.0f * random();
        }
    }
    // Slower than a small thing's, there is so much more lid to move
    m_blink = dead ? m_blink : std::max(m_blink - dt / 0.55f, 0.0f);
    m_film = dead ? 0.0f : std::max(m_film - dt / 0.8f, 0.0f);
    const float film = std::sin(m_film * glm::pi<float>());
    const float squintWanted = lying ? 0.62f : m_startle > 0.3f ? -0.24f : m_mode == Mode::Strike ? 0.3f : m_mode == Mode::Hunt ? 0.2f : m_mode == Mode::Linger ? 0.12f : 0.04f + 0.04f * std::sin(time * 0.5f);
    m_squint += (squintWanted - m_squint) * std::min(dt * 5.0f, 1.0f);
    // Wide on what it is after, a slit in the light, and slack once it is dead
    const float pupilWanted = dead ? 0.42f : m_startle > 0.75f ? 0.035f : m_startle > 0.0f || m_mode == Mode::Strike ? 0.27f : after ? 0.2f : minding ? 0.09f : 0.13f;
    m_pupil += (pupilWanted + (dead ? 0.0f : 0.012f * std::sin(time * 1.3f)) - m_pupil) * std::min(dt * (dead ? 0.5f : m_startle > 0.0f ? 9.0f : 3.0f), 1.0f);
    const bool repaint = std::abs(m_pupil - m_pupilDrawn) > 0.008f || m_film > 0.0f;

    m_gazeHeld -= dt;
    const float off = glm::distance(m_gaze, m_lookAt);
    if (m_gazeHeld <= 0.0f || off > 6.0f)
    {
        m_gaze = m_lookAt;
        m_gazeHeld = 0.25f + 0.9f * random();
    }
    const glm::quat glance = glm::rotation(glm::vec3(0.0f, 0.0f, -1.0f), m_glance);
    for (size_t e = 0; e < m_beads.size(); ++e)
    {
        Bead& bead = m_beads[e];
        const SkinWeights& hung = m_eyeWeights[bead.first];
        if (!dead)
        {
            const glm::mat4& bone = m_skinning[hung.bone[0]];
            const glm::vec3 to = glm::transpose(glm::mat3(Unscaled(bone))) * (m_gaze - glm::vec3(bone * glm::vec4(bead.centre, 1.0f)));
            // The smaller pair about on their own while it minds nothing
            const float own = !minding && e >= 2 ? 0.4f : 0.01f;
            const float turning = time * (e >= 2 ? 0.8f : 6.0f) + static_cast<float>(e) * 2.4f;
            const glm::quat wander = glm::quat(glm::vec3(own * 0.6f * std::sin(turning * 1.37f + 1.0f), own * std::sin(turning), 0.0f));
            const glm::vec3 way = glance * wander * (glm::length(to) > 1e-3f ? glm::normalize(to) : bead.facing);
            bead.turn = glm::slerp(bead.turn, glm::rotation(bead.facing, TurnedEye(bead.facing, glm::normalize(way), 0.62f)), 1.0f - std::exp(-dt * 26.0f));
        }
        const float blink = std::clamp(m_blink > 0.0f ? m_blink + 0.08f * static_cast<float>(e % 3) : 0.0f, 0.0f, 1.0f);
        const float shut = blink > 0.62f ? (1.0f - blink) / 0.38f : blink / 0.62f;
        // Dead, they stop where they are, or not much more than half over it
        bead.closed = dead ? bead.closed + (std::min(bead.closed, 0.55f) - bead.closed) * std::min(dt * 0.8f, 1.0f) : std::clamp(shut + m_squint * (1.0f - shut), -0.3f, 1.0f);
        const glm::mat3 turn = glm::mat3_cast(bead.turn);
        for (size_t k = 0; k < bead.count; ++k)
        {
            MeshVertex& vertex = m_eyeRest.vertices[bead.first + k];
            const MeshVertex& set = m_eyeStill[bead.first + k];
            vertex.position = bead.centre + turn * (set.position - bead.centre);
            vertex.normal = turn * set.normal;
            if (repaint && glm::dot(set.normal, bead.facing) > 0.1f)
            {
                const auto j = static_cast<int>(k) / (kBeadAround + 1);
                const auto i = static_cast<int>(k) % (kBeadAround + 1);
                vertex.color = BeadColour(bead.facing, static_cast<float>(i) / kBeadAround * kTau, static_cast<float>(j) / kBeadRings * glm::pi<float>(), m_pupil, time, film);
            }
        }
        PoseLids(e);
    }
    if (repaint)
    {
        m_pupilDrawn = m_pupil;
    }
}

// Its strands: a hide like its own drawn over sinew and a line of knuckles, down to a flat hooked club
glm::mat4 Giant::LidRing(size_t lid, int ring, float open)
{
    // Rooted inside the rim. Shut, it bends in over the front to meet the others; open, it is drawn up into a ragged lip
    constexpr std::array<float, kLids> kLong{0.8f, 0.72f, 0.84f, 0.7f, 0.77f};
    const float v = kTau * (static_cast<float>(lid) + 0.12f * std::sin(static_cast<float>(lid) * 2.3f)) / static_cast<float>(kLids) + 0.4f;
    const float bow = std::max(open, 0.0f);
    const float first = glm::mix(-0.2f, 0.12f, bow);
    const float curl = glm::mix(-1.9f, 0.5f, bow);
    const float step = glm::mix(1.0f, 0.42f, std::min(bow, 1.0f)) * kLong[lid] / static_cast<float>(kLidRings - 1);
    float angle = first;
    float along = 0.3f;
    float out = 0.64f;
    for (int k = 0; k < ring; ++k)
    {
        const float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(kLidRings - 1);
        // Curling from its tip first as it opens
        angle = first + curl * std::pow(t, glm::mix(0.9f, 1.5f, bow));
        along += std::cos(angle) * step;
        out += std::sin(angle) * step;
    }
    const float here = first + curl * std::pow(static_cast<float>(ring) / static_cast<float>(kLidRings - 1), glm::mix(0.9f, 1.5f, bow));
    const glm::vec3 outward{0.0f, std::cos(v), std::sin(v)};
    const glm::vec3 on = glm::vec3(std::cos(here), 0.0f, 0.0f) + outward * std::sin(here);
    const glm::vec3 up = outward * std::cos(here) - glm::vec3(std::sin(here), 0.0f, 0.0f);
    return glm::mat4(glm::vec4(on, 0.0f), glm::vec4(glm::cross(up, on), 0.0f), glm::vec4(up, 0.0f), glm::vec4(glm::vec3(along, 0.0f, 0.0f) + outward * out, 1.0f));
}

void Giant::MakeStrands(MeshLibrary& meshes)
{
    for (Lamp& lamp : m_lamps)
    {
        if (lamp.entity.IsValid())
        {
            m_scene.Destroy(lamp.entity);
            lamp.entity = Entity{};
        }
    }
    if (m_lampMesh.IsValid())
    {
        meshes.Release(m_lampMesh);
        m_lampMesh = MeshHandle{};
    }
    if (m_searches)
    {
        // What glows, behind its flaps
        const float size = m_bodyHeight * kLampSize;
        const std::string name = "giant_" + std::to_string(m_seed) + "_" + std::to_string(reinterpret_cast<uintptr_t>(this)) + "_lamp";
        const MeshData sac = Primitives::Sphere(size * kOrgan, 24, 32);
        m_lampMesh = meshes.Upload(sac, name);
        Material look = Material::Diffuse({0.5f, 0.45f, 0.36f}, 0.12f);
        look.weathering = 0.0f;
        for (size_t k = 0; k < m_lamps.size(); ++k)
        {
            m_lamps[k].entity = m_scene.CreateMeshEntity(name + std::to_string(k), Transform{}, m_lampMesh, look);
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_lamps[k].entity))
            {
                renderer->castsShadow = false;
                renderer->farVisible = true;
            }
        }
    }
    if (m_strandEntity.IsValid())
    {
        m_scene.Destroy(m_strandEntity);
        m_strandEntity = Entity{};
        meshes.Release(m_strandMesh);
        m_strandMesh = MeshHandle{};
    }
    m_strandRest.clear();
    m_strandFirst.assign(1, 0u);
    if (m_strands.empty())
    {
        return;
    }
    MeshData shape;
    for (size_t s = 0; s < m_strands.size(); ++s)
    {
        const Strand& strand = m_strands[s];
        const int frames = (static_cast<int>(strand.points.size()) - 1) * kStrandFine;
        const float step = strand.length / static_cast<float>(kStrandFine);
        const float total = step * static_cast<float>(frames);
        // Its inner side towards the middle of its body
        const float inner = std::atan2(strand.root.z, strand.root.x);
        const glm::vec3 in{0.0f, std::cos(inner), std::sin(inner)};
        const glm::vec3 wide{0.0f, -std::sin(inner), std::cos(inner)};
        const uint32_t grain = m_seed * 31u + static_cast<uint32_t>(s) * 7u;
        const auto club = [&](float t) { return strand.lamp ? 0.0f : std::exp(-std::pow((t - 0.92f) / 0.045f, 2.0f)); };
        // Swollen over each of its bones, drawn in between them
        const auto knuckle = [&](float t) { return std::pow(0.5f + 0.5f * std::cos(kTau * t * static_cast<float>(frames / kStrandFine)), 2.0f) * (1.0f - club(t)); };
        const auto thick = [&](float t)
        {
            const float root = std::max(1.0f - t * 9.0f, 0.0f);
            if (strand.lamp)
            {
                // Drawn in at the end, inside the neck of its light
                const float inside = glm::smoothstep(total - 0.5f * m_bodyHeight * kLampSize, total, t * total);
                return strand.thick * (1.0f + 1.5f * root * root) * (1.0f - 0.36f * t) * (1.0f - 0.6f * inside);
            }
            const float tip = t > 0.955f ? std::sqrt(std::max(1.0f - std::pow((t - 0.955f) / 0.045f, 2.0f), 0.0f)) : 1.0f;
            return strand.thick * (1.0f + 1.3f * root * root) * (1.0f - 0.74f * std::pow(t, 0.8f)) * tip;
        };
        const auto surface = [&](float t, float u)
        {
            const float r = thick(t);
            // Muscle down it, and skin drawn up in rolls
            const float cords = 0.1f * std::cos(3.0f * (u - inner) + 4.0f * t) + 0.05f * std::cos(7.0f * (u - inner) - 11.0f * t);
            const float back = glm::smoothstep(0.35f, 1.0f, -std::cos(u - inner));
            const float bones = (knuckle(t) - 0.35f * (1.0f - club(t))) * (0.18f + 0.5f * back) * (strand.lamp ? 0.4f : 1.0f);
            const float rolls = 0.16f * (Sdf::Fbm(glm::vec3(std::cos(u) * 0.7f, t * total / (strand.thick * 1.7f), std::sin(u) * 0.7f), grain, 3) - 0.5f);
            const glm::vec3 round = in * (std::cos(u - inner) * (1.0f - 0.45f * club(t))) + wide * (std::sin(u - inner) * (1.0f + 1.5f * club(t)));
            return round * (r * (1.0f + cords + rolls + bones));
        };
        const auto put = [&](int frame, const glm::vec3& at, const glm::vec3& normal, const glm::vec3& colour, float rough, float skin)
        {
            MeshVertex vertex;
            // Laid out straight for its hide, each its own stretch of it
            const float down = static_cast<float>(frame) * step + at.x;
            vertex.position = {at.y + static_cast<float>(s) * 3.7f, -down, at.z};
            vertex.normal = {normal.y, -normal.x, normal.z};
            vertex.color = SkinColour(colour, rough);
            vertex.uv = {skin, 0.0f};
            shape.vertices.push_back(vertex);
            m_strandRest.push_back({static_cast<uint32_t>(frame), at, normal});
            return static_cast<uint32_t>(shape.vertices.size() - 1);
        };
        const uint32_t first = static_cast<uint32_t>(shape.vertices.size());
        for (int k = 0; k <= frames; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(frames);
            for (int j = 0; j < kStrandRing; ++j)
            {
                const float u = kTau * static_cast<float>(j) / kStrandRing;
                const glm::vec3 at = surface(t, u);
                const glm::vec3 round = surface(t, u + 0.05f) - surface(t, u - 0.05f);
                const float e = 0.4f / static_cast<float>(frames);
                const glm::vec3 down = glm::vec3(2.0f * e * total, 0.0f, 0.0f) + surface(std::min(t + e, 1.0f), u) - surface(std::max(t - e, 0.0f), u);
                glm::vec3 normal = glm::cross(round, down);
                normal = glm::dot(normal, at) < 0.0f ? -normal : normal;
                normal = glm::length(normal) > 1e-7f ? glm::normalize(normal) : glm::vec3(1.0f, 0.0f, 0.0f);
                const float under = glm::smoothstep(0.1f, 0.8f, std::cos(u - inner));
                const glm::vec3 hung{at.y, -t * total, at.z};
                const float mark = SkinMarkingAt(m_look, hung, {normal.y, -normal.x, normal.z}, strand.thick * 5.0f) * (1.0f - under);
                const glm::vec3 hide = glm::mix(glm::mix(m_look.skin, m_look.markings, mark), m_look.underside, under * 0.35f);
                // The hide thin and pale over the bones, dark down between them and towards the end
                const float bare = knuckle(t) * glm::smoothstep(0.3f, 1.0f, -std::cos(u - inner)) * (strand.lamp ? 0.3f : 1.0f);
                const glm::vec3 worn = glm::mix(hide * glm::mix(0.72f, 1.0f, knuckle(t)), glm::vec3(0.4f, 0.33f, 0.27f), bare * 0.35f);
                put(k, at, normal, worn * (1.0f - (strand.lamp ? 0.0f : 0.45f) * glm::smoothstep(0.6f, 1.0f, t)), 0.85f, 1.0f);
            }
        }
        for (uint32_t r = 0; r < static_cast<uint32_t>(frames); ++r)
        {
            for (uint32_t j = 0; j < kStrandRing; ++j)
            {
                const uint32_t a = first + r * kStrandRing + j;
                const uint32_t b = first + r * kStrandRing + (j + 1) % kStrandRing;
                shape.indices.insert(shape.indices.end(), {a, b, a + kStrandRing, b, b + kStrandRing, a + kStrandRing});
            }
        }
        if (strand.lamp)
        {
            // Its light: the limb thickening into a blunt head, a hole in the end of it that shuts over what glows
            const float size = m_bodyHeight * kLampSize;
            const int head = frames + 1;
            const int organ = frames + 2;
            const int lids = frames + 3;
            const int neck = lids + static_cast<int>(kLids) * kLidRings;
            const auto rolled = [&](uint32_t n) { return static_cast<float>(((n + grain) * 2654435761u >> 9) % 4096u) / 4096.0f; };
            // Rings of vertices joined up, one after another
            const auto rings = [&](uint32_t from, uint32_t many, uint32_t round)
            {
                for (uint32_t k = 0; k + 1 < many; ++k)
                {
                    for (uint32_t j = 0; j < round; ++j)
                    {
                        const uint32_t p = from + k * round + j;
                        const uint32_t q = from + k * round + (j + 1) % round;
                        shape.indices.insert(shape.indices.end(), {p, q, p + round, q, q + round, p + round});
                    }
                }
            };
            const glm::vec3 raw{0.3f, 0.045f, 0.05f};
            const glm::vec3 deep{0.09f, 0.012f, 0.018f};
            const glm::vec3 pale = glm::mix(m_look.underside, glm::vec3(0.55f, 0.4f, 0.32f), 0.6f);

            constexpr int kRound = 48;
            struct Ring
            {
                float along;
                float wide;
                float inside;
            };
            constexpr Ring kKeys[] = {{-4.5f, 0.02f, 0.0f}, {-4.31f, 0.38f, 0.0f}, {-3.41f, 0.45f, 0.0f}, {-2.5f, 0.5f, 0.0f}, {-1.6f, 0.6f, 0.0f}, {-0.7f, 0.74f, 0.0f}, {-0.1f, 0.79f, 0.0f},
                                      {0.24f, 0.76f, 0.0f}, {0.42f, 0.68f, 0.35f}, {0.38f, 0.59f, 0.8f}, {0.1f, 0.53f, 1.0f}, {-0.35f, 0.5f, 1.0f}, {-0.7f, 0.34f, 1.0f}, {-0.82f, 0.02f, 1.0f}};
            constexpr int kKeyCount = static_cast<int>(std::size(kKeys));
            constexpr int kRings = (kKeyCount - 1) * 5;
            const auto key = [&](int k) { return kKeys[std::clamp(k, 0, kKeyCount - 1)]; };
            const auto smooth = [](float a, float b, float c, float d, float u) { return 0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u * u + (3.0f * b - a - 3.0f * c + d) * u * u * u); };
            const float limb = std::max(strand.thick * 0.78f / size, 0.38f);
            const auto skinAt = [&](int k, int j, float& inside)
            {
                const int from = std::min(k / 5, kKeyCount - 2);
                const float u = static_cast<float>(k - from * 5) / 5.0f;
                const Ring a = key(from - 1), b = key(from), c = key(from + 1), d = key(from + 2);
                float along = smooth(a.along, b.along, c.along, d.along, u);
                float wideness = std::max(smooth(a.wide, b.wide, c.wide, d.wide, u), 0.01f);
                // As thick as the limb where it comes out of it
                wideness = k < 5 ? limb * std::max(std::sqrt(static_cast<float>(k) / 5.0f), 0.02f) : std::max(wideness, glm::mix(limb, 0.3f, glm::smoothstep(-4.1f, -1.4f, along)));
                inside = std::clamp(glm::mix(b.inside, c.inside, u), 0.0f, 1.0f);
                const float v = kTau * static_cast<float>(j) / kRound;
                // Cords of muscle down it to the rim, and the line of its knuckles along the top
                const float rim = glm::smoothstep(-0.3f, 0.35f, along);
                const float cords = 0.055f * std::cos(9.0f * v + 1.6f * std::sin(2.0f * v + along)) * (1.0f - 0.5f * rim) + 0.12f * (Sdf::Fbm(glm::vec3(std::cos(v), std::sin(v), along) * 1.3f, grain, 3) - 0.5f);
                const float top = Wrap(v - kTau * 0.25f) / 0.3f;
                const float knuckles = std::exp(-top * top) * (0.07f + 0.13f * std::pow(0.5f + 0.5f * std::cos(along * 7.0f), 2.0f)) * (1.0f - rim);
                // Drawn up in rings down the inside
                const float gullet = 0.045f * std::cos(along * 26.0f) * glm::smoothstep(0.6f, 1.0f, inside);
                wideness *= 1.0f + (cords + knuckles) * (1.0f - 0.85f * inside) + gullet;
                return glm::vec3(along, std::cos(v) * wideness, std::sin(v) * wideness) * size;
            };
            const uint32_t sacFrom = static_cast<uint32_t>(shape.vertices.size());
            for (int k = 0; k <= kRings; ++k)
            {
                for (int j = 0; j < kRound; ++j)
                {
                    float inside = 0.0f;
                    float unused = 0.0f;
                    glm::vec3 at = skinAt(k, j, inside);
                    const glm::vec3 round = skinAt(k, (j + 1) % kRound, unused) - skinAt(k, (j + kRound - 1) % kRound, unused);
                    const glm::vec3 along = skinAt(std::min(k + 1, kRings), j, unused) - skinAt(std::max(k - 1, 0), j, unused);
                    glm::vec3 normal = glm::cross(round, along);
                    normal = glm::length(normal) > 1.0e-9f ? glm::normalize(normal) : glm::vec3(k < kRings / 2 ? -1.0f : 1.0f, 0.0f, 0.0f);
                    const float under = glm::smoothstep(0.1f, 0.8f, -normal.z);
                    const float mark = SkinMarkingAt(m_look, {at.y, -total - at.x, at.z}, {normal.y, -normal.x, normal.z}, strand.thick * 5.0f) * (1.0f - under);
                    glm::vec3 colour = glm::mix(glm::mix(m_look.skin, m_look.markings, mark), m_look.underside, under * 0.7f);
                    // Dark over the knuckles, sore and wet round the rim
                    colour *= 1.0f - 0.35f * glm::smoothstep(0.75f, 1.0f, normal.z);
                    const float thin = glm::smoothstep(-0.1f, 0.42f, at.x / size);
                    colour = glm::mix(colour, glm::mix(pale, raw, 0.55f), thin * 0.5f);
                    colour = glm::mix(colour, glm::mix(raw, deep, glm::smoothstep(0.5f, 1.0f, inside)), glm::smoothstep(0.1f, 0.6f, inside));
                    const float far = at.x;
                    at.x = k < kNeckRings ? 0.0f : at.x;
                    put(k < kNeckRings ? neck + k : head, at, normal, colour, glm::mix(0.8f, 0.2f, std::max(inside, thin * 0.5f)), 1.0f);
                    // Its hide carried on from the limb's
                    shape.vertices.back().position.y = -(total + 4.3f * size + far);
                }
            }
            rings(sacFrom, kRings + 1, kRound);

            // Its flaps: hide without, raw flesh within, thick at the edge and torn there
            constexpr int kLidRound = 28;
            for (uint32_t n = 0; n < kLids; ++n)
            {
                const uint32_t from = static_cast<uint32_t>(shape.vertices.size());
                for (int k = 0; k < kLidRings; ++k)
                {
                    const float t = static_cast<float>(k) / static_cast<float>(kLidRings - 1);
                    const float r = std::max(glm::length(glm::vec2(LidRing(n, k, 0.0f)[3].y, LidRing(n, k, 0.0f)[3].z)), 0.02f);
                    const float share = std::tan(glm::pi<float>() / static_cast<float>(kLids)) * r * 1.28f + 0.07f * (1.0f - t);
                    // Wide enough low down to stay joined as they fold back, drawn to a point at the end
                    const float spread = (share + 0.1f * std::exp(-std::pow((t - 0.22f) / 0.2f, 2.0f))) * (1.0f - 0.78f * glm::smoothstep(0.62f, 1.0f, t));
                    const float thickness = glm::mix(0.09f, 0.045f, t);
                    const auto across = [&](int j)
                    {
                        const float w = kTau * static_cast<float>(j) / kLidRound;
                        const float c = std::cos(w);
                        const float torn = 1.0f + 0.5f * (Sdf::Fbm(glm::vec3(t * 6.0f, c > 0.0f ? 3.0f : -3.0f, static_cast<float>(n)), grain, 3) - 0.5f) * std::abs(c);
                        const float y = spread * c * torn;
                        const float bow = y * y / (2.0f * std::max(r, 0.32f));
                        const float rim = 1.0f + 0.7f * glm::smoothstep(0.6f, 0.95f, std::abs(c));
                        const float lumps = 0.05f * (Sdf::Fbm(glm::vec3(y * 5.0f, t * 7.0f, static_cast<float>(n) + 9.0f), grain, 3) - 0.5f);
                        // Each laid over the next, as they close
                        return glm::vec2(y, std::sin(w) * thickness * rim - bow + 0.1f * c * (1.0f - 0.4f * t) + lumps);
                    };
                    for (int j = 0; j < kLidRound; ++j)
                    {
                        const glm::vec2 at = across(j);
                        const glm::vec2 on = across((j + 1) % kLidRound) - across((j + kLidRound - 1) % kLidRound);
                        glm::vec2 out{on.y, -on.x};
                        out = glm::length(out) > 1.0e-7f ? glm::normalize(out) : glm::vec2(0.0f, 1.0f);
                        const float w = kTau * static_cast<float>(j) / kLidRound;
                        const float within = glm::smoothstep(0.25f, -0.35f, std::sin(w));
                        const float edge = glm::smoothstep(0.7f, 1.0f, std::abs(std::cos(w)));
                        const float veins = glm::smoothstep(0.08f, 0.0f, std::abs(Sdf::Fbm(glm::vec3(at.x * 4.0f, t * 5.0f, static_cast<float>(n) * 5.0f), grain + 3u, 3) - 0.5f));
                        const glm::vec3 without = glm::mix(glm::mix(pale, raw, 0.45f), m_look.skin, 0.45f * (1.0f - t));
                        glm::vec3 colour = glm::mix(glm::mix(without, deep, veins * 0.45f), glm::mix(raw, deep, 0.35f + 0.5f * veins), within);
                        colour = glm::mix(colour, pale, edge * 0.35f);
                        put(lids + static_cast<int>(n) * kLidRings + k, glm::vec3(0.0f, at.x, at.y) * size, glm::vec3(0.0f, out.x, out.y), colour, glm::mix(0.5f, 0.24f, within) + 0.2f * edge, 1.0f);
                    }
                }
                rings(from, kLidRings, kLidRound);
                // Shut off at its tip
                const uint32_t tip = static_cast<uint32_t>(shape.vertices.size());
                put(lids + static_cast<int>(n) * kLidRings + kLidRings - 1, glm::vec3(0.05f, 0.0f, 0.0f) * size, glm::vec3(1.0f, 0.0f, 0.0f), raw, 0.2f, 1.0f);
                const uint32_t rim = from + (kLidRings - 1) * kLidRound;
                for (uint32_t j = 0; j < kLidRound; ++j)
                {
                    shape.indices.insert(shape.indices.end(), {rim + j, rim + (j + 1) % kLidRound, tip});
                }
            }

            // Veins over the organ, forking, dark against its light
            const auto vein = [&](auto&& self, glm::vec3 on, glm::vec3 way, float thickAt, int left, uint32_t roll) -> void
            {
                constexpr int kAlong = 9;
                constexpr int kVeinRound = 6;
                const uint32_t from = static_cast<uint32_t>(shape.vertices.size());
                for (int k = 0; k <= kAlong; ++k)
                {
                    way = glm::normalize(way - on * glm::dot(way, on));
                    const glm::vec3 beside = glm::cross(on, way);
                    const float r = thickAt * (1.0f - 0.55f * static_cast<float>(k) / kAlong);
                    for (int j = 0; j < kVeinRound; ++j)
                    {
                        const float w = kTau * static_cast<float>(j) / kVeinRound;
                        const glm::vec3 round = beside * std::cos(w) + on * std::sin(w);
                        put(organ, (on * kOrgan + round * r) * size, round, glm::vec3(0.14f, 0.012f, 0.02f), 0.2f, 0.0f);
                    }
                    way = glm::normalize(way + beside * (rolled(roll + static_cast<uint32_t>(k) * 7u) - 0.5f) * 0.9f);
                    on = glm::normalize(on + way * 0.085f);
                }
                rings(from, kAlong + 1, kVeinRound);
                if (left > 0)
                {
                    const glm::vec3 beside = glm::cross(on, way);
                    self(self, on, glm::normalize(way + beside * 0.7f), thickAt * 0.5f, left - 1, roll * 3u + 1u);
                    self(self, on, glm::normalize(way - beside * 0.6f), thickAt * 0.5f, left - 1, roll * 3u + 2u);
                }
            };
            for (uint32_t n = 0; n < 7; ++n)
            {
                const float v = kTau * (static_cast<float>(n) + 0.7f * rolled(n + 60u)) / 7.0f;
                const glm::vec3 out{0.0f, std::cos(v), std::sin(v)};
                vein(vein, glm::normalize(out - glm::vec3(0.35f, 0.0f, 0.0f)), glm::vec3(1.0f, 0.0f, 0.0f), 0.034f + 0.014f * rolled(n + 80u), 2, 100u + n * 41u);
            }

            m_strandFirst.push_back(static_cast<uint32_t>(shape.vertices.size()));
            continue;
        }
        // Bone through the hide: a spur off the back of its knuckles towards the end, each laid back up it
        const auto bone = [&](int frame, const glm::vec3& root, const glm::vec3& way, const glm::vec3& towards, float length, float wideness, float curl)
        {
            constexpr int kRound = 10;
            constexpr int kAlong = 9;
            const glm::vec3 across = glm::normalize(glm::cross(way, towards));
            const uint32_t from = static_cast<uint32_t>(shape.vertices.size());
            glm::vec3 middle = root;
            for (int k = 0; k <= kAlong; ++k)
            {
                const float v = static_cast<float>(k) / kAlong;
                const glm::vec3 along = way * std::cos(curl * v) + towards * std::sin(curl * v);
                const glm::vec3 over = glm::cross(across, along);
                const float r = wideness * (1.0f - 0.98f * std::pow(v, 1.4f));
                for (int j = 0; j < kRound; ++j)
                {
                    const float w = kTau * static_cast<float>(j) / kRound;
                    const glm::vec3 round = across * (std::cos(w) * 0.72f) + over * std::sin(w);
                    put(frame, middle + round * r, glm::normalize(round), glm::mix(glm::vec3(0.36f, 0.3f, 0.22f), glm::vec3(0.07f, 0.055f, 0.05f), glm::smoothstep(0.05f, 0.7f, v)), 0.45f, 0.0f);
                }
                middle += along * (length / kAlong);
            }
            for (uint32_t k = 0; k < kAlong; ++k)
            {
                for (uint32_t j = 0; j < kRound; ++j)
                {
                    const uint32_t p = from + k * kRound + j;
                    const uint32_t q = from + k * kRound + (j + 1) % kRound;
                    shape.indices.insert(shape.indices.end(), {p, q, p + kRound, q, q + kRound, p + kRound});
                }
            }
        };
        const glm::vec3 downward{1.0f, 0.0f, 0.0f};
        const int knuckles = frames / kStrandFine;
        for (int n = knuckles / 2; n * 20 < knuckles * 17; ++n)
        {
            const float t = static_cast<float>(n) / static_cast<float>(knuckles);
            const float side = (n % 2 == 0 ? 1.0f : -1.0f) * 0.35f;
            const glm::vec3 out = glm::normalize(wide * side - in);
            bone(n * kStrandFine, surface(t, inner + glm::pi<float>() - side) * 0.8f, glm::normalize(out - downward * 0.5f), -downward, thick(t) * 1.5f, thick(t) * 0.26f, 0.7f);
        }
        // Hooks along both edges of the club
        for (int n = 0; n < 8; ++n)
        {
            const float side = n % 2 == 0 ? 1.0f : -1.0f;
            const float t = 0.885f + 0.02f * static_cast<float>(n / 2);
            const int frame = std::clamp(static_cast<int>(t * total / step + 0.5f), 0, frames);
            const glm::vec3 edge = surface(t, inner + side * 1.3f);
            const float long_ = strand.thick * (0.75f - 0.07f * static_cast<float>(n / 2));
            const glm::vec3 offset{t * total - static_cast<float>(frame) * step, 0.0f, 0.0f};
            constexpr int kRound = 8;
            constexpr int kAlong = 6;
            const uint32_t from = static_cast<uint32_t>(shape.vertices.size());
            for (int k = 0; k <= kAlong; ++k)
            {
                const float v = static_cast<float>(k) / kAlong;
                // Out past the edge, then round to the inner side and back up
                const float bend = v * 1.9f;
                const auto on = [&](float angle) { return wide * (side * std::sin(angle) * 0.62f) + in * ((1.0f - std::cos(angle)) * 0.62f) - glm::vec3(0.25f * v, 0.0f, 0.0f); };
                const glm::vec3 middle = edge * 0.86f + offset + on(bend) * long_;
                const glm::vec3 way = glm::normalize(on(bend + 0.05f) - on(bend - 0.05f));
                const glm::vec3 c1 = glm::normalize(glm::cross(way, glm::vec3(1.0f, 0.0f, 0.0f)));
                const glm::vec3 c2 = glm::cross(way, c1);
                const float r = long_ * 0.16f * (1.0f - 0.97f * v);
                for (int j = 0; j < kRound; ++j)
                {
                    const float w = kTau * static_cast<float>(j) / kRound;
                    const glm::vec3 round = c1 * std::cos(w) + c2 * std::sin(w);
                    put(frame, middle + round * r, round, glm::mix(glm::vec3(0.42f, 0.35f, 0.25f), glm::vec3(0.1f, 0.08f, 0.07f), v), 0.5f, 0.0f);
                }
            }
            for (uint32_t k = 0; k < kAlong; ++k)
            {
                for (uint32_t j = 0; j < kRound; ++j)
                {
                    const uint32_t p = from + k * kRound + j;
                    const uint32_t q = from + k * kRound + (j + 1) % kRound;
                    shape.indices.insert(shape.indices.end(), {p, q, p + kRound, q, q + kRound, p + kRound});
                }
            }
        }
        m_strandFirst.push_back(static_cast<uint32_t>(shape.vertices.size()));
    }
    // Wound to face out
    for (size_t k = 0; k + 2 < shape.indices.size(); k += 3)
    {
        const MeshVertex& a = shape.vertices[shape.indices[k]];
        const MeshVertex& b = shape.vertices[shape.indices[k + 1]];
        const MeshVertex& c = shape.vertices[shape.indices[k + 2]];
        if (glm::dot(glm::cross(b.position - a.position, c.position - a.position), a.normal + b.normal + c.normal) < 0.0f)
        {
            std::swap(shape.indices[k + 1], shape.indices[k + 2]);
        }
    }
    const std::string name = "giant_" + std::to_string(m_seed) + "_" + std::to_string(reinterpret_cast<uintptr_t>(this)) + "_strands";
    m_strandMesh = meshes.CreateSkinned(shape, name);
    m_strandEntity = m_scene.CreateMeshEntity(name, Transform{}, m_strandMesh, SkinMaterial(m_look, 1.1f, m_hide));
    m_strandShape = std::move(shape);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_strandEntity))
    {
        renderer->castsShadow = true;
        renderer->blocksSky = false;
        renderer->farVisible = true;
    }
}

void Giant::MakeVisual(MeshLibrary& meshes, const MeshData& skin, const MeshData* glow, const MeshData* eyes, bool eyesGlow, bool dynamicEyes)
{
    m_eyesGlow = eyesGlow;
    const std::string prefix = "giant_" + std::to_string(m_seed) + "_" + std::to_string(reinterpret_cast<uintptr_t>(this));
    m_skinMesh = meshes.CreateSkinned(skin, prefix + "_skin");
    const Material flesh = SkinMaterial(m_look, m_kind == GiantKind::Walker ? 1.6f + m_size * 0.035f : 1.8f + m_size * 0.02f, m_hide);
    m_skinEntity = m_scene.CreateMeshEntity(prefix + "_skin", Transform{}, m_skinMesh, flesh);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_skinEntity))
    {
        renderer->castsShadow = true;
        renderer->blocksSky = false;
        renderer->farVisible = true;
    }
    if (glow != nullptr && !glow->indices.empty())
    {
        m_glowMesh = meshes.CreateDynamic(*glow, prefix + "_glow");
        Material lights = Material::Diffuse(glm::vec3(0.02f), 0.3f);
        lights.emissive = (glm::length(m_look.glow) > 0.01f ? m_look.glow : m_look.eyeGlow) * 3.0f;
        lights.weathering = 0.0f;
        m_glowFull = lights.emissive;
        m_glowEntity = m_scene.CreateMeshEntity(prefix + "_glow", Transform{}, m_glowMesh, lights);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_glowEntity))
        {
            renderer->castsShadow = false;
        }
    }
    if (eyes != nullptr && !eyes->indices.empty())
    {
        m_eyeMesh = dynamicEyes ? meshes.CreateDynamic(*eyes, prefix + "_eyes") : meshes.Upload(*eyes, prefix + "_eyes");
        // Lit, the eyes of some
        Material look = Material::Diffuse(glm::vec3(0.015f), 0.08f);
        look.emissiveByColour = true;
        look.emissive = eyesGlow ? m_look.eyeGlow * 1.6f : m_look.eyeGlow * 0.08f;
        look.weathering = 0.0f;
        m_eyeEntity = m_scene.CreateMeshEntity(prefix + "_eyes", Transform{}, m_eyeMesh, look);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_eyeEntity))
        {
            renderer->castsShadow = false;
        }
        MakeLids(skin);
        m_lidWeights.clear();
        for (const Bead& bead : m_beads)
        {
            m_lidWeights.insert(m_lidWeights.end(), Eyelids::kVertices, m_eyeWeights[bead.first]);
        }
        m_lidMesh = meshes.CreateSkinned(m_lidRest, prefix + "_lids");
        m_lidEntity = m_scene.CreateMeshEntity(prefix + "_lids", Transform{}, m_lidMesh, flesh);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_lidEntity))
        {
            renderer->castsShadow = false;
        }
    }
}

// The strider

namespace
{
// A part sculpted as a distance field and meshed (Sdf, SurfaceNets)
MeshData Sculpt(const glm::vec3& lo, const glm::vec3& hi, float cell, const std::function<float(const glm::vec3&)>& field,
                const CreatureAnatomy& look, float markScale, size_t target, const glm::vec3& top = {0.0f, 1.0f, 0.0f},
                const std::function<void(const glm::vec3&, glm::vec3&, float&)>& paint = {})
{
    return Sculpted(
        [&]
        {
            const DistanceGrid grid = SampleDistance(lo, hi, cell, field);
            MeshData mesh = LargestPiece(SurfaceNets(grid));
            if (mesh.indices.size() / 3 > target)
            {
                std::vector<uint32_t> kept;
                mesh = LargestPiece(SimplifyMesh(mesh, target, cell * 0.05f, kept));
            }
            const auto normalAt = [&](const glm::vec3& p)
            {
                const float h = cell * 0.5f;
                const glm::vec3 n{field(p + glm::vec3(h, 0, 0)) - field(p - glm::vec3(h, 0, 0)), field(p + glm::vec3(0, h, 0)) - field(p - glm::vec3(0, h, 0)),
                                  field(p + glm::vec3(0, 0, h)) - field(p - glm::vec3(0, 0, h))};
                const float length = glm::length(n);
                return length > 1e-6f ? n / length : glm::vec3(0.0f, 1.0f, 0.0f);
            };
            for (MeshVertex& vertex : mesh.vertices)
            {
                glm::vec3 p = vertex.position;
                p -= normalAt(p) * field(p);
                vertex.position = p;
                vertex.normal = normalAt(p);
                const float back = glm::smoothstep(-0.4f, 0.5f, glm::dot(vertex.normal, top));
                const glm::vec3 shaded = glm::mix(look.underside, look.skin, back);
                const float mark = SkinMarkingAt(look, p, vertex.normal, markScale);
                glm::vec3 colour = glm::mix(shaded, look.markings, mark);
                float covered = 1.0f;
                if (paint)
                {
                    paint(p, colour, covered);
                }
                vertex.color = SkinColour(colour, glm::mix(0.4f, 0.9f, covered));
                vertex.uv = {covered, 0.0f};
            }
            return mesh;
        });
}

glm::quat AlongY(const glm::vec3& along)
{
    const float length = glm::length(along);
    if (length < 1e-5f)
    {
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
    return glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), along / length);
}

// Its length along the bone, its knee's hinge across it, and the outside of the bend to its front
glm::quat LegFrame(const glm::vec3& along, const glm::vec3& front)
{
    const float length = glm::length(along);
    const glm::vec3 y = length > 1e-5f ? along / length : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 x = front - y * glm::dot(front, y);
    if (glm::length(x) < 1e-3f)
    {
        return AlongY(along);
    }
    const glm::vec3 right = glm::normalize(x);
    return glm::normalize(glm::quat_cast(glm::mat3(right, y, glm::cross(right, y))));
}

// One part into the whole mesh, every point of it the given bone's
void AddPart(MeshData& whole, std::vector<SkinWeights>& weights, const MeshData& part, int bone)
{
    const uint32_t first = static_cast<uint32_t>(whole.vertices.size());
    whole.vertices.insert(whole.vertices.end(), part.vertices.begin(), part.vertices.end());
    for (const uint32_t index : part.indices)
    {
        whole.indices.push_back(first + index);
    }
    SkinWeights one;
    one.bone[0] = static_cast<uint8_t>(bone);
    one.weight[0] = 1.0f;
    weights.insert(weights.end(), part.vertices.size(), one);
}


} // namespace

// Where a thigh lies on the hull as it stands
glm::mat4 Giant::RestThigh(const Leg& leg, float height) const
{
    const glm::vec3 off{leg.stance.x - leg.hip.x, 0.0f, leg.stance.z - leg.hip.z};
    const glm::vec3 out = glm::normalize(off + glm::vec3(1e-4f, 0.0f, 0.0f));
    const float ankle = m_legThick * kAnkle;
    const float a = leg.upper;
    const float b = leg.lower - ankle;
    const glm::vec3 toFoot = off - glm::vec3(0.0f, height + leg.hip.y - ankle, 0.0f);
    const float d = std::min(glm::length(toFoot), (a + b) * 0.98f);
    const glm::vec3 along = glm::normalize(toFoot);
    const float x = (a * a - b * b + d * d) / (2.0f * d);
    glm::vec3 bend = glm::vec3(0.0f, 1.0f, 0.0f) + out * 0.5f;
    bend = glm::normalize(bend - along * glm::dot(bend, along));
    const glm::vec3 knee = along * x + bend * std::sqrt(std::max(a * a - x * x, 0.0f));
    return glm::translate(glm::mat4(1.0f), leg.hip) * glm::mat4_cast(LegFrame(knee, bend));
}

void Giant::PickHide(bool bare)
{
    const uint32_t roll = (m_seed * 2246822519u) ^ (m_seed >> 7u);
    if (bare && (roll >> 9u) % 100u < 45u)
    {
        // Hairless and sallow, bruised, no colour of its own
        constexpr std::array<glm::vec3, 4> kSkins{glm::vec3(0.6f, 0.47f, 0.36f), glm::vec3(0.56f, 0.4f, 0.33f), glm::vec3(0.66f, 0.55f, 0.45f), glm::vec3(0.47f, 0.4f, 0.3f)};
        constexpr std::array<glm::vec3, 3> kBruises{glm::vec3(0.3f, 0.15f, 0.2f), glm::vec3(0.34f, 0.13f, 0.12f), glm::vec3(0.25f, 0.2f, 0.13f)};
        m_hide = "skin_person";
        m_look.skin = kSkins[(roll >> 3u) % kSkins.size()];
        m_look.underside = glm::mix(m_look.skin, glm::vec3(0.72f, 0.6f, 0.52f), 0.5f);
        m_look.markings = kBruises[(roll >> 5u) % kBruises.size()];
        m_look.pattern = (roll >> 7u) % 2u == 0u ? SkinPattern::Mottled : SkinPattern::Veined;
        m_look.photophores = 0;
        return;
    }
    constexpr std::array<const char*, 5> kSets{"skin_hide", "skin_scales", "skin_beads", "skin_shell", "skin_sinew"};
    m_hide = kSets[(roll >> 11u) % kSets.size()];
    // Never bright all over at that size
    const auto dull = [](const glm::vec3& c) { return glm::mix(glm::vec3(glm::dot(c, glm::vec3(0.3f, 0.6f, 0.1f))), c, 0.78f) * 0.82f; };
    m_look.skin = dull(m_look.skin);
    m_look.underside = dull(m_look.underside);
}

void Giant::BuildWalker(MeshLibrary& meshes)
{
    SeededRandom random(static_cast<uint64_t>(m_seed) * 2862933555777941757ull + 3037000493ull);
    // How big, and every proportion of it, its own
    const float h = 18.0f + 52.0f * std::pow(random.Unit(), 2.2f);
    m_bodyHeight = h;
    m_size = h;
    m_speed = 2.4f + h * 0.045f;
    m_maxHealth = 1500.0f + 90.0f * h;
    m_health = m_maxHealth;
    const GiantTrunk trunk(m_seed, h);
    using Trunk = GiantTrunk::Kind;
    const Trunk build = trunk.What();
    m_build = GiantTrunk::Name(build);
    PickHide(build != Trunk::Hull);
    m_upright = build == Trunk::Column;
    const glm::vec3 radii = trunk.Radii();
    const float slight = std::min({radii.x, radii.y, radii.z}); // how thick it is where it is thinnest
    m_bodyRadii = radii;
    const float hump = random.Range(0.0f, 1.0f);
    const float sag = random.Range(0.2f, 1.0f);
    const int segments = random.Unit() < 0.3f ? 2 + static_cast<int>(random.Unit() * 2.0f) : 0; // A body in sections, now and then
    const int spines = random.Unit() < 0.45f ? 3 + static_cast<int>(random.Unit() * 8.0f) : 0;
    const float spineLength = radii.y * random.Range(0.4f, 1.3f);
    const bool plated = random.Unit() < 0.4f;
    const uint32_t grain = m_seed * 31u + 7u;
    const float cell = trunk.Cell();
    // The head's size, known before the hull
    const float hl = h * random.Range(0.07f, 0.12f);
    std::function<float(const glm::vec3&)> hullField;

    // Its legs first
    const float pick = random.Unit();
    const float heavy = random.Unit();
    const float thick = h * (build == Trunk::Torso  ? glm::mix(0.013f, 0.019f, heavy)
                             : build == Trunk::Sacs   ? glm::mix(0.02f, 0.033f, heavy)
                             : build == Trunk::Column ? glm::mix(0.014f, 0.024f, heavy)
                                                      : glm::mix(0.016f, 0.034f, heavy));
    m_legThick = thick;
    // How far past straight its legs are, its knees standing up over its back at the most
    const float bow = random.Range(1.22f, build == Trunk::Torso ? 1.62f : 1.4f);
    const float share = random.Range(0.43f, 0.55f);
    const bool spurred = random.Unit() < 0.5f;
    const bool knobbed = random.Unit() < 0.5f;
    const auto stand = [&](const glm::vec3& hip, const glm::vec3& stance)
    {
        Leg leg;
        leg.hip = hip;
        leg.stance = stance;
        const float reach = glm::length(glm::vec3(stance.x - hip.x, h + hip.y, stance.z - hip.z));
        leg.upper = reach * bow * share;
        leg.lower = reach * bow - leg.upper;
        leg.foot = m_position + Yawed(m_yaw) * stance;
        leg.foot.y = m_position.y;
        leg.from = leg.to = leg.foot;
        m_legs.push_back(leg);
    };
    // Round it, but the front quarter left for its head
    const auto ring = [&](int count, const glm::vec3& at, float spread, float uneven)
    {
        const float turned = random.Range(-0.3f, 0.3f);
        for (int k = 0; k < count; ++k)
        {
            const float angle = glm::pi<float>() * 0.3f + turned + (kTau - glm::pi<float>() * 0.6f) * (static_cast<float>(k) + 0.5f) / static_cast<float>(count) +
                                random.Range(-uneven, uneven);
            const glm::vec3 hip = glm::vec3(std::sin(angle) * at.x, at.y, -std::cos(angle) * at.z);
            stand(hip, glm::normalize(glm::vec3(hip.x, 0.0f, hip.z)) * spread);
        }
    };
    // Down both sides of it, in pairs: one side from the front, then the other from the back
    const auto pairs = [&](const std::vector<float>& along, const glm::vec3& at, float spread, float open)
    {
        for (const float side : {1.0f, -1.0f})
        {
            for (size_t k = 0; k < along.size(); ++k)
            {
                const float z = side > 0.0f ? along[k] : along[along.size() - 1 - k];
                stand({side * at.x, at.y, z * radii.z}, {side * spread, 0.0f, z * radii.z + z * open});
            }
        }
    };
    switch (build)
    {
    case Trunk::Torso:
        pairs(pick < 0.6f ? std::vector<float>{-0.5f, 0.64f} : std::vector<float>{-0.66f, -0.3f, 0.64f}, {radii.x * 0.78f, radii.y * 0.42f, 0.0f}, h * random.Range(0.38f, 0.52f), h * 0.3f);
        break;
    case Trunk::Sacs:
        ring(4 + static_cast<int>(pick * 4.99f), {radii.x * 0.72f, radii.y * 0.12f, radii.z * 0.66f}, h * 0.6f, 0.2f);
        break;
    case Trunk::Column:
        ring(3 + static_cast<int>(pick * 2.99f), {radii.x * 0.72f, -radii.y * 0.62f, radii.z * 0.72f}, h * random.Range(0.42f, 0.6f), 0.08f);
        break;
    default:
        ring(pick < 0.28f ? 3 : pick < 0.55f ? 4 : pick < 0.72f ? 5 : pick < 0.88f ? 6 : pick < 0.95f ? 7 : 8, {radii.x * 0.78f, -radii.y * 0.1f, radii.z * 0.72f}, h * 0.62f, 0.08f);
        break;
    }
    // Fewer triangles to each, the more it has
    const auto budget = [&](size_t most) { return static_cast<size_t>(static_cast<float>(most) * std::min(1.0f, 5.0f / static_cast<float>(m_legs.size()))); };

    // Where its head hangs, and its neck out to there
    const glm::vec3 neckRoot = trunk.NeckRoot();
    const float neckLong = hl * random.Range(0.7f, 2.3f);
    const float neckRise = random.Range(-0.55f, 0.4f);
    switch (build)
    {
    case Trunk::Torso:
        m_neck = {0.0f, neckRoot.y + neckRise * neckLong, -(radii.z + neckLong)};
        break;
    case Trunk::Column:
        m_neck = {0.0f, neckRoot.y + hl * (0.6f + neckRise), -(radii.z + hl * 0.5f + neckLong * 0.25f)};
        break;
    default:
        m_neck = {0.0f, -radii.y * 0.3f, -(radii.z + hl * 0.35f)};
        break;
    }

    for (Leg& leg : m_legs)
    {
        leg.rest = RestThigh(leg, h);
    }

    MeshData whole;
    m_weights.clear();
    const auto other = [&](const glm::vec3& p)
    {
        float d = trunk.Distance(p);
        const float root = std::max(hl * 0.4f, slight * 0.36f);
        const glm::vec3 bend = glm::mix(neckRoot, m_neck, 0.5f) + glm::vec3(0.0f, neckLong * 0.16f, 0.0f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, neckRoot, bend, root, hl * 0.33f), slight * 0.2f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, bend, m_neck, hl * 0.33f, hl * 0.31f), hl * 0.1f);
        for (const Leg& leg : m_legs)
        {
            const glm::vec3 outward = glm::normalize(glm::vec3(leg.stance.x - leg.hip.x, 0.0f, leg.stance.z - leg.hip.z) + glm::vec3(1e-4f));
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::mix(trunk.Core(leg.hip.z), leg.hip, 0.4f), leg.hip + outward * thick * 0.5f + glm::vec3(0.0f, thick * 0.3f, 0.0f), thick * 2.1f, thick * 1.9f), thick * 1.3f);
        }
        return d + (Sdf::Fbm(p / (slight * 0.55f), grain, 3) - 0.5f) * slight * 0.1f;
    };
    // The hull: long or round, a hump or none, a sagging belly
    {
        const auto field = [&](const glm::vec3& p)
        {
            if (build != Trunk::Hull)
            {
                return other(p);
            }
            float d = Sdf::Ellipsoid(p, radii);
            if (segments > 0)
            {
                for (int s = 0; s < segments; ++s)
                {
                    const float z = (static_cast<float>(s) - static_cast<float>(segments - 1) * 0.5f) * radii.z * 0.7f;
                    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, 0.0f, z), radii * glm::vec3(1.08f, 1.05f, 0.45f)), radii.y * 0.15f);
                }
            }
            if (hump > 0.25f)
            {
                d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, radii.y * 0.55f, radii.z * 0.1f), radii * glm::vec3(0.6f, 0.55f * hump + 0.2f, 0.7f)), radii.y * 0.4f);
            }
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, -radii.y * 0.55f * sag, radii.z * 0.2f), radii * glm::vec3(0.55f, 0.5f * sag + 0.1f, 0.55f)),
                                 radii.y * 0.5f);
            for (int k = 0; k < spines; ++k)
            {
                const float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(spines) * 1.6f - 0.8f;
                const glm::vec3 base{0.0f, radii.y * 0.75f * std::sqrt(std::max(1.0f - t * t, 0.1f)), t * radii.z};
                // Never finer at the tip than the hull's grid can hold
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, base, base + glm::vec3(0.0f, spineLength, radii.z * 0.25f), std::max(radii.y * 0.14f, cell * 4.0f),
                                                       std::max(radii.y * 0.03f, cell * 2.2f)),
                                     radii.y * 0.1f);
            }
            // The neck: out of the front of the hull and down to where the head hangs
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, -radii.y * 0.1f, -radii.z * 0.75f), glm::vec3(0.0f, -radii.y * 0.3f, -(radii.z + hl * 0.35f)),
                                                   std::max(hl * 0.55f, radii.y * 0.45f), hl * 0.38f),
                                 radii.y * 0.25f);
            for (const Leg& leg : m_legs)
            {
                // Its shoulders, heavy where the legs are hung
                const glm::vec3 outward = glm::normalize(glm::vec3(leg.hip.x, 0.0f, leg.hip.z) + glm::vec3(1e-4f));
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, leg.hip * 0.55f + glm::vec3(0.0f, radii.y * 0.15f, 0.0f), leg.hip + outward * thick * 0.5f + glm::vec3(0.0f, thick * 0.3f, 0.0f), thick * 3.0f, thick * 1.9f), thick * 1.6f);
            }
            {
                // Its backbone standing up through the skin, and its ribs down its sides
                const float high = glm::smoothstep(0.1f, 0.7f, p.y / radii.y);
                const float across = p.x / (radii.x * 0.15f);
                const float bone = 0.5f + 0.5f * std::cos(p.z / (radii.z * 0.26f) * kTau);
                d -= high * std::exp(-across * across) * (0.35f + 0.65f * bone) * radii.y * 0.16f;
                const float side = glm::smoothstep(0.35f, 0.8f, std::abs(p.x) / radii.x) * (1.0f - glm::smoothstep(0.3f, 0.8f, p.y / radii.y)) * glm::smoothstep(-1.0f, -0.4f, p.y / radii.y);
                const float rib = std::pow(0.5f + 0.5f * std::cos((p.z / radii.z - 0.35f * p.y / radii.y) / 0.3f * kTau), 2.0f);
                d -= side * rib * radii.y * 0.075f;
            }
            if (plated)
            {
                const float across = p.z / (radii.z * 0.22f);
                const float ridge = std::abs(across - std::floor(across) - 0.5f);
                d -= std::max(p.y / radii.y, 0.0f) * (0.5f - ridge) * radii.y * 0.12f;
            }
            return d + (Sdf::Fbm(p / (radii.y * 0.6f), grain, 3) - 0.5f) * radii.y * 0.18f;
        };
        glm::vec3 high = radii * 1.5f + glm::vec3(spineLength + thick * 3.0f + cell * 3.0f + hl);
        glm::vec3 low = -high;
        if (build != Trunk::Hull)
        {
            high = radii * 1.25f + glm::vec3(thick * 4.0f + cell * 3.0f);
            low = -high;
            low.y -= build == Trunk::Sacs ? radii.y * 1.2f : 0.0f;
            low = glm::min(low, m_neck - glm::vec3(hl * 0.6f));
            high = glm::max(high, m_neck + glm::vec3(hl * 0.6f));
        }
        AddPart(whole, m_weights,
                Sculpt(low, high, cell * 1.2f, field, m_look, h * 0.05f, 14000, {0.0f, 1.0f, 0.0f}),
                0);
        hullField = field;
        // Its lights along its flanks, on the few whose family has them
        m_glowRest = MeshData{};
        m_glowWeights.clear();
        if (glm::length(m_look.glow) > 0.01f && m_look.photophores > 0)
        {
            std::vector<glm::vec4> beads;
            const int rows = 1 + static_cast<int>(random.Unit() * 3.0f);
            for (int side = -1; side <= 1; side += 2)
            {
                for (int k = 0; k < rows * 11; ++k)
                {
                    const float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(rows * 11) * 1.6f - 0.8f;
                    const float along = m_upright ? radii.y * t : radii.z * t;
                    const glm::vec3 inside = build == Trunk::Hull ? glm::vec3(0.0f, radii.y * (-0.1f + 0.25f * static_cast<float>(k % rows)), along)
                                             : m_upright          ? trunk.Within({0.0f, along * 0.75f, radii.z * 0.2f * static_cast<float>(k % rows)})
                                                                  : trunk.Core(along) + glm::vec3(0.0f, slight * 0.12f * static_cast<float>(k % rows), 0.0f);
                    const glm::vec3 at = OnSkin(field, inside, glm::vec3(static_cast<float>(side), 0.0f, 0.0f), radii.x * 2.0f);
                    // Sunk in the skin, no two alike
                    const float size = h * random.Range(0.0022f, 0.0044f);
                    beads.push_back({at.x - static_cast<float>(side) * size * 0.45f, at.y, at.z, size});
                }
            }
            m_glowRest = Beads(beads);
            SkinWeights one;
            one.weight[0] = 1.0f;
            m_glowWeights.assign(m_glowRest.vertices.size(), one);
        }
    // Withered arms, folded against it
    if (build == Trunk::Torso || build == Trunk::Column)
    {
        const float roll = random.Unit();
        const int sets = roll < 0.25f ? 0 : roll < 0.8f ? 1 : 2;
        const float armLong = h * random.Range(0.15f, 0.27f);
        const float armThick = h * random.Range(0.0075f, 0.0115f);
        for (int k = 0; k < sets * 2; ++k)
        {
            const float side = k % 2 == 0 ? 1.0f : -1.0f;
            const float down = static_cast<float>(k / 2);
            const glm::vec3 inside = trunk.Within(m_upright ? glm::vec3(side * radii.x * 0.3f, radii.y * (0.62f - 0.3f * down), -radii.z * 0.1f)
                                                            : glm::vec3(side * radii.x * 0.35f, radii.y * 0.1f, -radii.z * (0.78f - 0.34f * down)));
            const glm::vec3 shoulder = OnSkin(field, inside, glm::vec3(side, -0.25f, -0.35f), radii.x * 2.0f);
            const GiantArm arm(shoulder, glm::mix(shoulder, inside, 0.5f), side, armLong * (1.0f - 0.25f * down), armThick * (1.0f - 0.15f * down), m_seed + 13u * static_cast<uint32_t>(k));
            const auto shape = [&](const glm::vec3& p) { return arm.Distance(p) + (Sdf::Fbm(p / (armThick * 1.1f), grain + 31u + static_cast<uint32_t>(k), 2) - 0.5f) * armThick * 0.22f; };
            AddPart(whole, m_weights, Sculpt(arm.low, arm.high, std::max(armThick * 0.22f, 0.035f), shape, m_look, h * 0.03f, 6500), ArmBone(m_arms.size()));
            m_arms.push_back({shoulder, side, random.Range(0.0f, kTau)});
        }
    }
    }

    // The head: a skull
    {
        enum class HeadKind { Long, Maw, Blunt, Crested };
        uint32_t headPick = m_seed * 0x9E3779B1u;
        headPick ^= headPick >> 16;
        const HeadKind kind = static_cast<HeadKind>((headPick * 0x85EBCA6Bu >> 24) % 4u);
        const float drawnSnout = random.Range(0.8f, 1.3f);
        const float snout = kind == HeadKind::Blunt     ? 0.45f + (drawnSnout - 0.8f) * 0.4f
                          : kind == HeadKind::Crested   ? 1.3f + (drawnSnout - 0.8f) * 0.8f
                                                        : drawnSnout; // the muzzle's length, against the head's
        const float dome = random.Range(0.9f, 1.2f) * (kind == HeadKind::Blunt ? 1.1f : 1.0f); // how high the braincase
        const float brow = random.Range(0.8f, 1.25f) * (kind == HeadKind::Blunt ? 1.5f : 1.0f);                                      // how heavy the brows
        const bool ridged = random.Unit() < 0.5f;
        const bool horned = random.Unit() < 0.5f && kind != HeadKind::Crested;
        const bool fourEyes = random.Unit() < 0.3f;
        // How wide it is against the usual, and how deep its muzzle
        const float widen = kind == HeadKind::Blunt ? 1.1f : kind == HeadKind::Crested ? 0.82f : kind == HeadKind::Maw ? 1.1f : 1.0f;
        const float deep = kind == HeadKind::Blunt ? 1.1f : kind == HeadKind::Crested ? 0.85f : kind == HeadKind::Maw ? 1.35f : 1.0f;
        const float muzzleEnd = hl * (0.55f + 0.95f * snout);
        const glm::vec3 socket{hl * 0.2f * widen, hl * 0.13f, -hl * 0.62f};
        // Its smaller eyes, up over the brow and clear of the ones under it
        const glm::vec3 upperEye{hl * 0.05f, hl * (0.17f + 0.05f * brow), hl * 0.17f};
        // A maw's mouth low and long, the jaw under it deep
        const float mouthY = kind == HeadKind::Maw ? -hl * 0.18f : -hl * 0.13f;
        const float toothScale = kind == HeadKind::Maw ? 1.7f : 1.0f;
        // Teeth down both sides of the mouth, over its lip
        const auto teeth = [&](const glm::vec3& p)
        {
            const glm::vec3 mirror{std::abs(p.x), p.y, p.z};
            float d = 1.0e9f;
            for (int k = 0; k < 7; ++k)
            {
                const float z = -hl * 0.48f - (muzzleEnd - hl * 0.55f) * static_cast<float>(k) / 6.0f;
                // In the lip, which draws in towards the tip
                const float back = std::clamp((-z - hl * 0.5f) / std::max(muzzleEnd - hl * 0.5f, 0.01f), 0.0f, 1.0f);
                const float lengthwise = (-z - (hl * 0.3f + muzzleEnd) * 0.5f) / ((muzzleEnd - hl * 0.3f) * 0.5f);
                const float upright = (mouthY + hl * 0.05f) / (hl * (0.24f - 0.08f * back) * deep);
                const float lip = hl * (0.27f - 0.11f * back) * std::sqrt(std::max(1.0f - lengthwise * lengthwise - upright * upright, 0.0f));
                const float sideX = std::min(hl * (0.25f - 0.1f * static_cast<float>(k) / 6.0f), std::max(lip * 0.92f, hl * 0.03f)) * widen;
                const float longest = k == 5 ? 1.8f : 1.0f;
                d = std::min(d, Sdf::RoundCone(mirror, glm::vec3(sideX, mouthY + hl * 0.03f, z), glm::vec3(sideX * 0.97f, mouthY - hl * 0.05f * longest * toothScale, z),
                                               hl * 0.022f * std::sqrt(toothScale), hl * 0.004f));
            }
            return d;
        };
        // Its lower jaw, apart
        const float hingeZ = -hl * 0.42f;
        // The inside of its mouth: a ribbed roof up in the skull, a trough down in the jaw, and its throat
        const float mouthFront = -(muzzleEnd - hl * 0.17f);
        const float mouthBack = -hl * 0.46f;
        const auto alongMouth = [&](float z) { return std::clamp((mouthBack - z) / (mouthBack - mouthFront), 0.0f, 1.0f); };
        const auto hollowAt = [&](const glm::vec3& p, float wide, float high)
        {
            const glm::vec2 across{p.x / wide, (p.y - mouthY) / high};
            return std::max((glm::length(across) - 1.0f) * std::min(wide, high), std::max(mouthFront - p.z, p.z - mouthBack - hl * 0.04f));
        };
        const auto palate = [&](const glm::vec3& p)
        {
            const float t = alongMouth(p.z);
            const float wide = hl * (0.17f - 0.1f * t) * widen;
            const float rib = std::sin(p.z * glm::two_pi<float>() / (hl * 0.12f) + std::abs(p.x) / (hl * 0.07f));
            return hollowAt(p, wide, wide * 0.8f + hl * 0.012f * rib);
        };
        const auto trough = [&](const glm::vec3& p)
        {
            const float t = alongMouth(p.z);
            return hollowAt(p, hl * (0.135f - 0.085f * t) * widen, hl * (0.07f - 0.035f * t) * std::max(deep, 1.0f));
        };
        const auto throat = [&](const glm::vec3& p)
        { return Sdf::RoundCone(p, glm::vec3(0.0f, mouthY + hl * 0.02f, -hl * 0.5f), glm::vec3(0.0f, mouthY + hl * 0.05f, -hl * 0.1f), hl * 0.115f, hl * 0.07f); };
        const auto paintMouth = [&](const glm::vec3& p, glm::vec3& colour, float& covered)
        {
            const float edge = hl * 0.035f;
            const float inside = 1.0f - glm::smoothstep(0.0f, edge, p.y >= mouthY ? std::abs(palate(p)) : std::abs(trough(p)));
            const float back = glm::smoothstep(mouthFront, mouthBack + hl * 0.1f, p.z);
            // The gums at the foot of its teeth, and the lip's edge
            const float gum = p.z < mouthBack && p.z > -muzzleEnd ? 1.0f - glm::smoothstep(hl * 0.012f, hl * 0.05f, std::max(teeth(p), std::abs(p.y - mouthY) - hl * 0.05f)) : 0.0f;
            colour = glm::mix(colour, glm::vec3(0.24f, 0.045f, 0.05f), gum * 0.8f);
            colour = glm::mix(colour, glm::mix(glm::vec3(0.4f, 0.11f, 0.11f), glm::vec3(0.13f, 0.02f, 0.025f), back), inside);
            const float gullet = 1.0f - glm::smoothstep(0.0f, edge * 1.4f, std::abs(throat(p)));
            colour = glm::mix(colour, glm::vec3(0.025f, 0.005f, 0.006f), gullet);
            // The teeth stained at the root
            const float tooth = 1.0f - glm::smoothstep(hl * 0.003f, hl * 0.012f, std::abs(teeth(p)));
            const float down = glm::smoothstep(mouthY + hl * 0.02f, mouthY - hl * 0.05f * toothScale, p.y);
            colour = glm::mix(colour, glm::mix(glm::vec3(0.2f, 0.12f, 0.06f), glm::vec3(0.58f, 0.5f, 0.36f), down), tooth * glm::smoothstep(mouthY + hl * 0.035f, mouthY + hl * 0.01f, p.y));
            covered = 1.0f - std::max({inside, gullet, tooth, gum * 0.8f});
        };
        const auto jawRegion = [&](const glm::vec3& p) { return std::max(std::max(p.y - mouthY, p.z - hingeZ), -(teeth(p) - hl * 0.01f)); };
        m_jawHinge = glm::vec3(0.0f, mouthY, hingeZ);
        const auto flesh = [&](const glm::vec3& p)
        {
            const glm::vec3 mirror{std::abs(p.x), p.y, p.z};
            // The skull itself made in a space squeezed or stretched across
            const glm::vec3 w{p.x / widen, p.y, p.z};
            const glm::vec3 wMirror{std::abs(w.x), w.y, w.z};
            // The braincase, and the ball at the neck's end it turns on
            float d = Sdf::Ellipsoid(w - glm::vec3(0.0f, hl * 0.1f, -hl * 0.3f), glm::vec3(hl * 0.4f, hl * 0.36f * dome, hl * 0.46f)) * 0.8f;
            d = Sdf::SmoothUnion(d, glm::length(w) - hl * 0.3f, hl * 0.18f);
            // The muzzle
            const float along = std::clamp((-p.z - hl * 0.5f) / std::max(muzzleEnd - hl * 0.5f, 0.01f), 0.0f, 1.0f);
            const glm::vec3 muzzleRadii{hl * (0.27f - 0.11f * along), hl * (0.24f - 0.08f * along) * deep, (muzzleEnd - hl * 0.3f) * 0.5f};
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(w - glm::vec3(0.0f, -hl * 0.03f, -(hl * 0.3f + muzzleEnd) * 0.5f), muzzleRadii) * 0.8f, hl * 0.16f);
            // The brows, overhanging the sockets
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(wMirror - glm::vec3(hl * 0.2f, socket.y + hl * (0.07f + 0.08f * brow), -hl * 0.58f), glm::vec3(hl * 0.17f, hl * 0.08f * brow, hl * 0.15f)) * 0.8f,
                                 hl * 0.06f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(wMirror - glm::vec3(hl * 0.29f, -hl * 0.04f, -hl * 0.45f), glm::vec3(hl * 0.1f, hl * 0.1f, hl * 0.24f)) * 0.8f,
                                 hl * 0.08f);
            d *= std::min(widen, 1.0f);
            // A maw's jaw
            if (kind == HeadKind::Maw)
            {
                d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(w - glm::vec3(0.0f, mouthY - hl * 0.14f, -(hl * 0.25f + muzzleEnd) * 0.5f), glm::vec3(hl * 0.24f, hl * 0.15f, (muzzleEnd - hl * 0.15f) * 0.5f)) * 0.8f,
                                     hl * 0.1f);
            }
            // The bone of its lower jaw, both sides meeting at the tip
            if (kind != HeadKind::Maw && kind != HeadKind::Blunt)
            {
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(mirror, glm::vec3(hl * 0.11f * widen, mouthY - hl * 0.075f, -hl * 0.45f), glm::vec3(hl * 0.03f, mouthY - hl * 0.06f, -(muzzleEnd - hl * 0.1f)), hl * 0.085f, hl * 0.062f),
                                     hl * 0.05f);
            }
            // A crested one's crest
            if (kind == HeadKind::Crested)
            {
                const glm::vec3 thin{p.x * 2.2f, p.y, p.z};
                d = Sdf::SmoothUnion(d, 0.45f * Sdf::RoundCone(thin, glm::vec3(0.0f, hl * 0.3f * dome, -hl * 0.5f), glm::vec3(0.0f, hl * 0.72f, hl * 0.8f), hl * 0.2f, hl * 0.12f),
                                     hl * 0.08f);
            }
            // A blunt one's heavy jaw
            if (kind == HeadKind::Blunt)
            {
                d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, mouthY - hl * 0.08f, -(hl * 0.25f + muzzleEnd) * 0.5f), glm::vec3(hl * 0.31f, hl * 0.13f, (muzzleEnd - hl * 0.2f) * 0.5f)) * 0.8f,
                                     hl * 0.1f);
            }
            // A ridge down the middle of the skull
            if (ridged)
            {
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, hl * 0.3f * dome, -hl * 0.55f), glm::vec3(0.0f, hl * 0.42f * dome, hl * 0.1f), hl * 0.06f,
                                                       hl * 0.05f),
                                     hl * 0.08f);
            }
            if (horned)
            {
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(mirror, glm::vec3(hl * 0.27f, hl * 0.3f, -hl * 0.35f), glm::vec3(hl * 0.42f, hl * 0.55f, hl * 0.2f), hl * 0.09f,
                                                       hl * 0.05f),
                                     hl * 0.06f);
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(mirror, glm::vec3(hl * 0.42f, hl * 0.55f, hl * 0.2f), glm::vec3(hl * 0.5f, hl * 0.5f, hl * 0.75f), hl * 0.05f,
                                                       hl * 0.025f),
                                     hl * 0.04f);
            }
            // The sockets, deep under the brows
            d = Sdf::SmoothCut(d, Sdf::RoundCone(mirror, socket, socket + glm::vec3(hl * 0.02f, 0.0f, -hl * 0.3f), hl * 0.1f, hl * 0.085f), hl * 0.03f);
            if (fourEyes)
            {
                const glm::vec3 upper = socket + upperEye;
                d = Sdf::SmoothCut(d, Sdf::RoundCone(mirror, upper, upper + glm::vec3(hl * 0.01f, 0.0f, -hl * 0.25f), hl * 0.055f, hl * 0.045f), hl * 0.02f);
            }
            // The mouth: cut the length of the muzzle along each side
            const float slot = std::max(std::abs(p.y - mouthY) - hl * 0.018f, -p.z - muzzleEnd + hl * 0.02f);
            d = Sdf::SmoothCut(d, std::max(slot, p.z + hl * 0.42f), hl * 0.01f);
            d = Sdf::SmoothCut(d, std::min(std::max(palate(p), mouthY - p.y), std::max(trough(p), p.y - mouthY)), hl * 0.015f);
            d = Sdf::SmoothCut(d, throat(p), hl * 0.02f);
            // Nostrils: two slits on top near its end
            d = Sdf::SmoothCut(d, Sdf::Ellipsoid(mirror - glm::vec3(hl * 0.07f * widen, hl * 0.08f * deep, -(muzzleEnd - hl * 0.12f)), glm::vec3(hl * 0.025f, hl * 0.04f, hl * 0.07f)) * 0.8f,
                               hl * 0.01f);
            return d + (Sdf::Fbm(p / (hl * 0.22f), grain + 5u, 2) - 0.5f) * hl * 0.04f;
        };
        const auto field = [&](const glm::vec3& p) { return std::min(flesh(p), teeth(p)); };
        const glm::vec3 reach{hl * 0.9f * std::max(widen, 1.0f), hl * 1.2f, std::max(muzzleEnd + hl * 0.3f, hl * 1.3f)};
        m_jawBone = 2 + 2 * static_cast<int>(m_legs.size());
        // How much of a point goes with the jaw: all of it before the corner of the mouth, less and less behind that
        const auto withJaw = [&](size_t first, bool skull)
        {
            for (size_t v = first; v < whole.vertices.size(); ++v)
            {
                const glm::vec3 p = whole.vertices[v].position;
                if (skull && p.y > mouthY)
                {
                    m_weights[v].bone[0] = 1;
                    continue;
                }
                const float behind = glm::smoothstep(hingeZ - hl * 0.16f, hingeZ, p.z);
                const float low = glm::mix(1.0f, 1.0f - glm::smoothstep(mouthY - hl * 0.16f, mouthY, p.y), behind);
                const float jaw = skull && p.z < hingeZ - hl * 0.02f ? 0.0f : low * (1.0f - glm::smoothstep(hingeZ, hingeZ + hl * 0.42f, p.z));
                m_weights[v].bone[0] = 1;
                m_weights[v].weight[0] = 1.0f - jaw;
                m_weights[v].bone[1] = static_cast<uint8_t>(m_jawBone);
                m_weights[v].weight[1] = jaw;
            }
        };
        const size_t skullFrom = whole.vertices.size();
        // The skull on the head's bone
        AddPart(whole, m_weights, Sculpt(-reach, reach, std::max(hl * 0.03f, 0.05f), [&](const glm::vec3& p) { return std::max(field(p), -jawRegion(p)); }, m_look,
                                         hl * 0.3f, 11000, {0.0f, 1.0f, 0.0f}, paintMouth),
                1);
        withJaw(skullFrom, true);
        const size_t jawFrom = whole.vertices.size();
        const float overlap = hl * 0.03f;
        AddPart(whole, m_weights,
                Sculpt(-reach, glm::vec3(reach.x, mouthY + overlap + hl * 0.06f, hingeZ + overlap + hl * 0.06f), std::max(hl * 0.024f, 0.05f),
                       [&](const glm::vec3& p) { return std::max(flesh(p), std::max(p.y - mouthY, p.z - hingeZ - overlap)); }, m_look, hl * 0.3f, 6500, {0.0f, 1.0f, 0.0f}, paintMouth),
                m_jawBone);
        withJaw(jawFrom, false);
        // Its tongue, lying in the jaw
        {
            const float tip = mouthFront + hl * 0.12f;
            const float flat = 2.1f;
            const float lie = mouthY - hl * 0.022f;
            const auto tongue = [&](const glm::vec3& p)
            {
                const glm::vec3 q{p.x / widen, (p.y - lie) * flat, p.z};
                float d = Sdf::RoundCone(q, glm::vec3(0.0f, 0.0f, mouthBack - hl * 0.02f), glm::vec3(0.0f, 0.0f, glm::mix(mouthBack, tip, 0.6f)), hl * 0.12f, hl * 0.095f);
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(q, glm::vec3(0.0f, 0.0f, glm::mix(mouthBack, tip, 0.55f)), glm::vec3(0.0f, hl * 0.02f, tip), hl * 0.095f, hl * 0.045f), hl * 0.03f);
                d /= flat;
                const float line = p.x / (hl * 0.022f);
                d += p.y > lie ? hl * 0.014f * std::exp(-line * line) : 0.0f;
                return d + (Sdf::Fbm(p / (hl * 0.05f), grain + 17u, 2) - 0.5f) * hl * 0.016f;
            };
            AddPart(whole, m_weights,
                    Sculpt({-hl * 0.2f * widen, lie - hl * 0.1f, tip - hl * 0.1f}, {hl * 0.2f * widen, lie + hl * 0.1f, mouthBack + hl * 0.16f}, std::max(hl * 0.02f, 0.04f), tongue, m_look,
                           hl * 0.3f, 1400, {0.0f, 1.0f, 0.0f},
                           [&](const glm::vec3& p, glm::vec3& colour, float& covered)
                           {
                               const float back = glm::smoothstep(tip, mouthBack, p.z);
                               const float line = p.x / (hl * 0.03f);
                               colour = glm::mix(glm::vec3(0.46f, 0.15f, 0.15f), glm::vec3(0.16f, 0.03f, 0.035f), back) * (1.0f - 0.35f * std::exp(-line * line));
                               covered = 0.0f;
                           }),
                    m_jawBone);
        }
        // Its eyes, sunk in the sockets and looking out forward
        std::vector<glm::vec4> eyes;
        for (const float side : {-1.0f, 1.0f})
        {
            eyes.push_back({side * socket.x, socket.y, socket.z - hl * 0.035f, hl * 0.068f});
            if (fourEyes)
            {
                eyes.push_back({side * (socket.x + upperEye.x), socket.y + upperEye.y, socket.z + upperEye.z - hl * 0.02f, hl * 0.038f});
            }
        }
        MakeBeads(eyes, 0.3f);
        SkinWeights one;
        one.bone[0] = 1;
        one.weight[0] = 1.0f;
        m_eyeWeights.assign(m_eyeRest.vertices.size(), one);
    }

    for (size_t k = 0; k < m_legs.size(); ++k)
    {
        const Leg& leg = m_legs[k];
        const uint32_t legGrain = grain + 100u * static_cast<uint32_t>(k + 1);
        const float upper = leg.upper;
        const float lower = leg.lower;
        const auto thigh = [&](const glm::vec3& p)
        {
            // A haunch, thin toward the knee, the muscle under it and a tendon over the top
            float d = Sdf::RoundCone(p, glm::vec3(-thick * 0.4f, -thick * 2.6f, 0.0f), glm::vec3(0.0f, thick * 3.2f, 0.0f), thick * 0.5f, thick * 1.28f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, thick * 3.2f, 0.0f), glm::vec3(0.0f, upper * 0.45f, 0.0f), thick * 1.28f, thick * 0.95f), thick * 0.3f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, upper * 0.4f, 0.0f), glm::vec3(0.0f, upper, 0.0f), thick * 1.05f, thick * 0.78f), thick * 0.4f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(-thick * 0.75f, upper * 0.3f, thick * 0.25f), {thick * 1.05f, upper * 0.24f, thick * 0.95f}), thick * 0.5f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(thick * 0.45f, upper * 0.4f, -thick * 0.45f), {thick * 0.95f, upper * 0.22f, thick * 0.9f}), thick * 0.35f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(thick * 0.95f, upper * 0.3f, 0.0f), glm::vec3(thick * 0.85f, upper * 0.98f, 0.0f), thick * 0.2f, thick * 0.28f), thick * 0.35f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(-thick * 0.9f, upper * 0.45f, thick * 0.3f), glm::vec3(-thick * 0.75f, upper * 0.97f, thick * 0.45f), thick * 0.24f, thick * 0.2f), thick * 0.3f);
            // The two ends of its knee's hinge
            const float knuckle = thick * (knobbed ? 1.12f : 1.0f);
            for (const float side : {-1.0f, 1.0f})
            {
                d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, upper, side * thick * 0.5f), {knuckle, knuckle, thick * 0.62f}), thick * 0.22f);
            }
            return d + (Sdf::Fbm(p * glm::vec3(1.0f, 0.3f, 1.0f) / (thick * 0.8f), legGrain, 3) - 0.5f) * thick * 0.3f;
        };
        const auto shin = [&](const glm::vec3& p)
        {
            // Its head between the hinge's ends with the kneecap on it, a calf, the bone's edge down its front, and an ankle
            float d = Sdf::RoundCone(p, glm::vec3(0.0f), glm::vec3(0.0f, lower * 0.16f, 0.0f), thick * 1.02f, thick * 0.8f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, lower * 0.14f, 0.0f), glm::vec3(0.0f, lower - thick * kAnkle, 0.0f), thick * 0.8f, thick * 0.42f), thick * 0.3f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(thick * 0.95f, thick * 0.1f, 0.0f), {thick * 0.5f, thick * 0.95f, thick * 0.7f}), thick * 0.25f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(-thick * 0.55f, lower * 0.2f, 0.0f), {thick * 0.8f, lower * 0.15f, thick * 0.85f}), thick * 0.4f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(thick * 0.8f, lower * 0.06f, 0.0f), glm::vec3(thick * 0.42f, lower * 0.7f, 0.0f), thick * 0.24f, thick * 0.12f), thick * 0.25f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(-thick * 0.75f, lower * 0.3f, 0.0f), glm::vec3(-thick * 0.55f, lower - thick * 0.8f, 0.0f), thick * 0.2f, thick * 0.22f), thick * 0.25f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, lower - thick * kAnkle, 0.0f), glm::vec3(thick * 0.6f)), thick * 0.25f);
            if (spurred)
            {
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, lower * 0.33f, 0.0f), glm::vec3(thick * 1.8f, lower * 0.3f, 0.0f), thick * 0.4f, thick * 0.08f),
                                     thick * 0.3f);
            }
            return d + (Sdf::Fbm(p * glm::vec3(1.0f, 0.3f, 1.0f) / (thick * 0.7f), legGrain + 3u, 3) - 0.5f) * thick * 0.2f;
        };
        // Its foot, on the ankle: three claws to stand on, two before and one behind, and the pads under them
        const auto foot = [&](const glm::vec3& p)
        {
            const float sole = thick * kAnkle;
            float d = Sdf::Ellipsoid(p, glm::vec3(thick * 0.62f, thick * 0.6f, thick * 0.66f));
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(thick * 0.15f, sole - thick * 0.3f, 0.0f), {thick * 0.95f, thick * 0.3f, thick * 0.85f}), thick * 0.3f);
            for (int toe = 0; toe < kToes; ++toe)
            {
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f), ToeJoint(toe) - glm::vec3(0.0f, thick * 0.02f, 0.0f), thick * 0.5f, thick * 0.4f), thick * 0.2f);
            }
            return d + (Sdf::Fbm(p / (thick * 0.6f), legGrain + 6u, 3) - 0.5f) * thick * 0.14f;
        };
        // A toe past its joint: its knuckle, the pad under that, and the claw it ends in
        const auto toeOf = [&](int toe, const glm::vec3& at)
        {
            const float sole = thick * kAnkle;
            const glm::vec3 way = ToeWay(toe);
            const float length = thick * (toe == 0 ? 1.6f : 2.4f);
            const glm::vec3 joint = ToeJoint(toe);
            const glm::vec3 p = at + joint;
            const glm::vec3 knuckle = joint - glm::vec3(0.0f, thick * 0.04f, 0.0f);
            const glm::vec3 tip = glm::vec3(0.0f, sole - thick * 0.12f, 0.0f) + way * length;
            float d = Sdf::Ellipsoid(p - knuckle, glm::vec3(thick * 0.43f, thick * 0.42f, thick * 0.43f));
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, knuckle, glm::mix(knuckle, tip, 0.62f), thick * 0.38f, thick * 0.24f), thick * 0.12f);
            d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, sole - thick * 0.22f, 0.0f) - joint, {thick * 0.42f, thick * 0.22f, thick * 0.42f}), thick * 0.15f);
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::mix(knuckle, tip, 0.6f), tip + way * thick * 0.14f, thick * 0.2f, thick * 0.06f), thick * 0.06f);
            return d + (Sdf::Fbm(p / (thick * 0.6f), legGrain + 6u, 3) - 0.5f) * thick * 0.1f;
        };
        const float legCell = std::max(thick * 0.2f, 0.07f);
        // Its thigh grown out of the hull, the skin round its root the hull's own, drawn between the two as it swings
        {
            const glm::mat4 bind = leg.rest;
            const glm::vec3 reach{thick * 6.6f};
            const auto rooted = [&](const glm::vec3& p)
            {
                const float d = thigh(p);
                const float from = glm::length(p);
                if (from > thick * 9.0f)
                {
                    return d;
                }
                // Sunk under the hull's own skin away from it
                const float body = hullField(glm::vec3(bind * glm::vec4(p, 1.0f))) + thick * (0.05f + 0.9f * glm::smoothstep(3.6f, 6.0f, from / thick));
                return Sdf::SmoothUnion(d, std::max(body, from - thick * 6.4f), thick * 1.5f);
            };
            MeshData part = Sculpt(-reach, glm::vec3(reach.x, upper + thick * 2.2f, reach.z), legCell, rooted, m_look, h * 0.04f, budget(7500), {1.0f, 0.0f, 0.0f});
            const size_t first = m_weights.size();
            AddPart(whole, m_weights, part, 2 + 2 * static_cast<int>(k));
            for (size_t v = 0; v < part.vertices.size(); ++v)
            {
                const glm::vec3 at = part.vertices[v].position;
                const glm::vec3 on{bind * glm::vec4(at, 1.0f)};
                const float body = (1.0f - glm::smoothstep(thick * 0.15f, thick * 2.8f, hullField(on))) * (1.0f - glm::smoothstep(thick * 3.4f, thick * 7.0f, at.y));
                SkinWeights& weights = m_weights[first + v];
                weights.bone[1] = static_cast<uint8_t>(HipBone(k));
                weights.weight[0] = 1.0f - body;
                weights.weight[1] = body;
                // Marked as each is
                const auto hide = [&](const glm::vec3& p, const glm::vec3& normal, float up, float scale)
                { return glm::mix(glm::mix(m_look.underside, m_look.skin, glm::smoothstep(-0.4f, 0.5f, up)), m_look.markings, SkinMarkingAt(m_look, p, normal, scale)); };
                const glm::vec3 normal = part.vertices[v].normal;
                const glm::vec3 turned = glm::mat3(bind) * normal;
                whole.vertices[first + v].color = SkinColour(glm::mix(hide(at, normal, normal.x, h * 0.04f), hide(on, turned, turned.y, h * 0.05f), body), 0.9f);
            }
        }
        {
            MeshData part = Sculpt(glm::vec3(-thick * 2.4f), glm::vec3(thick * 3.0f, lower + thick * 1.0f, thick * 2.4f), legCell, shin, m_look, h * 0.04f, budget(4500), {1.0f, 0.0f, 0.0f});
            // Its markings on from the thigh's
            for (MeshVertex& vertex : part.vertices)
            {
                const glm::vec3 shaded = glm::mix(m_look.underside, m_look.skin, glm::smoothstep(-0.4f, 0.5f, vertex.normal.x));
                vertex.color = SkinColour(glm::mix(shaded, m_look.markings, SkinMarkingAt(m_look, vertex.position + glm::vec3(0.0f, upper, 0.0f), vertex.normal, h * 0.04f)), 0.9f);
            }
            AddPart(whole, m_weights, part, 3 + 2 * static_cast<int>(k));
        }
        AddPart(whole, m_weights, Sculpt(glm::vec3(-thick * 2.4f, -thick * 1.2f, -thick * 2.4f), glm::vec3(thick * 3.0f, thick * 1.4f, thick * 2.4f), std::max(thick * 0.14f, 0.06f), foot, m_look, h * 0.04f, budget(1900),
                                         {0.0f, -1.0f, 0.0f}),
                FootBone(k));
        for (int toe = 0; toe < kToes; ++toe)
        {
            AddPart(whole, m_weights, Sculpt(glm::vec3(-thick * 1.7f, -thick * 0.8f, -thick * 1.7f), glm::vec3(thick * 1.7f, thick * 1.3f, thick * 1.7f), std::max(thick * 0.12f, 0.05f),
                                             [&](const glm::vec3& p) { return toeOf(toe, p); }, m_look, h * 0.04f, budget(700), {0.0f, -1.0f, 0.0f}),
                    ToeBone(k, toe));
        }
    }
    m_rest = whole;
    m_skinning.assign(3 + (4 + kToes) * m_legs.size() + m_arms.size(), glm::mat4(1.0f)); // Hull, head, legs, jaw, feet, toes, the hull again as each thigh has it, and arms

    // The strands hanging from its belly
    if (random.Unit() < 0.6f)
    {
        // Any number from one to nine
        const int count = 1 + static_cast<int>(std::pow(random.Unit(), 1.3f) * 8.99f);
        for (int k = 0; k < count; ++k)
        {
            Strand strand;
            const float drawn = random.Unit();
            strand.thick = h * random.Range(0.008f, 0.016f);
            // Out of its flanks, behind its head and clear of its hips and of one another
            float best = -1.0f;
            for (int n = 0; n < 10; ++n)
            {
                const float side = (k + (n >= 5 ? 1 : 0)) % 2 == 0 ? 1.0f : -1.0f;
                const float u = std::fmod(drawn + 0.2f * static_cast<float>(n), 1.0f);
                const glm::vec3 wish = m_upright                 ? glm::vec3(side * radii.x * 0.5f, radii.y * glm::mix(0.2f, 0.66f, u), radii.z * 0.1f)
                                       : build == Trunk::Torso ? glm::vec3(side * radii.x * 0.5f, radii.y * 0.1f, radii.z * glm::mix(-0.62f, -0.12f, u))
                                                               : glm::vec3(side * radii.x * 0.5f, radii.y * 0.08f, radii.z * glm::mix(-0.42f, 0.34f, u));
                const glm::vec3 inside = build == Trunk::Hull ? wish : trunk.Within(wish);
                const glm::vec3 at = OnSkin(hullField, inside, glm::vec3(side, -0.3f, 0.12f), slight * 4.0f);
                float room = glm::distance(at, neckRoot) * 0.8f;
                for (const Leg& leg : m_legs)
                {
                    room = std::min(room, glm::distance(at, leg.hip) - thick);
                }
                for (const Strand& grown : m_strands)
                {
                    room = std::min(room, glm::distance(at, grown.root) * 1.5f);
                }
                if (room > best)
                {
                    best = room;
                    strand.root = at - glm::vec3(side * strand.thick * 0.6f, 0.0f, 0.0f);
                }
            }
            const int links = 10 + static_cast<int>(random.Unit() * 8.0f);
            const float total = h * random.Range(0.85f, 1.05f);
            strand.length = total / static_cast<float>(links);
            (void)random.Range(0.1f, 0.6f); // keeps each seed's giant the same
            strand.phase = random.Range(0.0f, kTau);
            const glm::vec3 start = m_position + glm::vec3(0.0f, h, 0.0f) + Yawed(m_yaw) * strand.root;
            for (int i = 0; i <= links; ++i)
            {
                strand.points.push_back(start - glm::vec3(0.0f, strand.length * static_cast<float>(i), 0.0f));
            }
            strand.speed.assign(strand.points.size(), glm::vec3(0.0f));
            m_strands.push_back(std::move(strand));
        }
    }
    // Where its lights' limbs grow from, on its back behind its neck
    for (size_t k = 0; k < kLampsMost; ++k)
    {
        // Any after the first to either side of it
        const float aside = k == 0 ? 0.0f : k == 1 ? -0.45f : 0.45f;
        const float back = k == 0 ? -0.4f : -0.2f;
        const glm::vec3 wish = m_upright ? glm::vec3(radii.x * aside, radii.y * (k == 0 ? 0.6f : 0.46f), 0.0f) : glm::vec3(radii.x * aside, radii.y * 0.1f, radii.z * back);
        const glm::vec3 out = m_upright ? glm::vec3(aside, 0.3f, 1.0f) : glm::vec3(aside * 0.6f, 1.0f, 0.0f);
        m_lampRoot[k] = OnSkin(hullField, build == Trunk::Hull ? wish : trunk.Within(wish), out, slight * 4.0f) - glm::normalize(out) * (h * 0.008f);
    }
    if (m_searches)
    {
        GrowLamps();
    }
    if (t_into != nullptr)
    {
        return;
    }
    FindJawTip();
    MakeVisual(meshes, m_rest, m_glowRest.indices.empty() ? nullptr : &m_glowRest, &m_eyeRest, true, true);
    MakeStrands(meshes);

    // What rounds find: all of it but its toes, its body in pieces
    for (int bone = 0; bone < static_cast<int>(m_skinning.size()); ++bone)
    {
        if (bone >= ToeBone(0, 0) && bone < HipBone(0))
        {
            continue;
        }
        const int pieces = bone == 0 ? 6 : bone == 1 || bone == m_jawBone ? 2 : bone < FootBone(0) || bone >= ArmBone(0) ? 3 : 1;
        for (const std::vector<glm::vec3>& flesh : HitPieces(m_rest, m_weights, bone, pieces))
        {
            BoneBox box;
            box.bone = bone;
            box.head = bone == 1 || (m_jawBone > 1 && bone == m_jawBone);
            box.body = m_physics.CreateHull(flesh, Transform{}, BodyMotion::Kinematic, 1000.0f, PhysicsLayer::Hitbox);
            if (box.body.IsValid())
            {
                m_boxes.push_back(box);
            }
        }
    }
    m_bodyY = m_position.y + h;
}

size_t Giant::LampsOf() const
{
    const uint32_t roll = ((m_seed * 2654435761u) >> 20) % 100u;
    return roll < 45u ? 1u : roll < 80u ? 2u : kLampsMost;
}

void Giant::GrowLamps()
{
    m_lamps.assign(LampsOf(), Lamp{});
    for (size_t k = 0; k < m_lamps.size(); ++k)
    {
        Strand strand;
        strand.lamp = true;
        strand.which = k;
        strand.thick = m_bodyHeight * (k == 0 ? 0.0145f : 0.0125f);
        strand.root = m_lampRoot[k];
        constexpr int kLinks = 17;
        // Long enough to go up over its head and out past it
        const float ahead = std::clamp(m_lampRoot[k].z - m_neck.z + m_bodyHeight * 0.06f, m_bodyHeight * 0.24f, m_bodyHeight * 0.6f);
        strand.length = (ahead * 1.3f + m_bodyHeight * 0.08f) * (k == 0 ? 1.0f : k == 1 ? 1.12f : 0.86f) / kLinks;
        strand.phase = static_cast<float>(m_seed % 63u) * 0.1f + 2.1f * static_cast<float>(k);
        const glm::vec3 start = m_position + glm::vec3(0.0f, m_bodyHeight, 0.0f) + Yawed(m_yaw) * strand.root;
        const glm::vec3 hung = Yawed(m_yaw) * glm::normalize(glm::vec3(0.0f, 0.5f, -0.86f));
        for (int i = 0; i <= kLinks; ++i)
        {
            strand.points.push_back(start + hung * (strand.length * static_cast<float>(i)));
        }
        strand.speed.assign(strand.points.size(), glm::vec3(0.0f));
        m_lamps[k].at = strand.points.back();
        m_strands.push_back(std::move(strand));
    }
}

glm::vec3 Giant::ToeWay(int toe)
{
    const float a = toe == 0 ? glm::pi<float>() : toe == 1 ? 0.65f : -0.65f;
    return {std::cos(a), 0.0f, std::sin(a)};
}

glm::vec3 Giant::FootFor(const GiantWorld& world, size_t index, const glm::vec3& ahead, float round) const
{
    // Where it would put this foot, turned so much further round
    const Leg& leg = m_legs[index];
    const glm::quat facing = Yawed(m_yaw + round);
    const float spread = glm::length(leg.stance);
    const glm::vec3 out = leg.stance / std::max(spread, 1e-3f);
    // The best of a few places about there
    if (world.ground)
    {
        const float reach = (leg.upper + leg.lower) * 0.94f;
        const glm::vec3 hip = glm::vec3(m_position.x, m_bodyY, m_position.z) + facing * leg.hip + ahead;
        float best = -1.0e9f;
        glm::vec3 found{0.0f};
        for (int roofs = 0; roofs < 2 && best < -1.0e8f; ++roofs)
        for (const float turn : {0.0f, 0.18f, -0.18f, 0.36f, -0.36f})
        {
            for (const float far : {1.0f, 0.86f, 1.14f})
            {
                const glm::vec3 way = glm::angleAxis(turn, glm::vec3(0.0f, 1.0f, 0.0f)) * out;
                glm::vec3 at = m_position + facing * (way * (spread * far)) + ahead;
                float footY = world.ground(at.x, at.z);
                const float built = world.builtUp ? world.builtUp(at.x, at.z) : 0.0f;
                if (built > 0.0f)
                {
                    // A roof only when nothing on the ground is in reach, and room on it for all of the foot
                    if (roofs == 0 || !world.roof)
                    {
                        continue;
                    }
                    const float roof = world.roof(at.x, at.z);
                    bool inside = roof > -1.0e8f;
                    for (const glm::vec2 d : {glm::vec2(2.0f, 0.0f), glm::vec2(-2.0f, 0.0f), glm::vec2(0.0f, 2.0f), glm::vec2(0.0f, -2.0f)})
                    {
                        inside = inside && std::abs(world.roof(at.x + d.x, at.z + d.y) - roof) < 0.5f;
                    }
                    if (!inside)
                    {
                        continue;
                    }
                    footY = roof;
                }
                if (glm::distance(hip, glm::vec3(at.x, footY, at.z)) > reach)
                {
                    continue;
                }
                // Nor stepped across anything taller than it lifts a foot
                if (world.builtUp && roofs == 0)
                {
                    bool tall = false;
                    for (const float u : {0.25f, 0.5f, 0.75f})
                    {
                        const glm::vec3 p = glm::mix(leg.foot, at, u);
                        tall = tall || world.builtUp(p.x, p.z) > m_bodyHeight * 0.4f - 3.0f;
                    }
                    if (tall)
                    {
                        continue;
                    }
                }
                // Nor its leg down through a building's wall
                if (world.builtUp && built <= 0.0f)
                {
                    bool through = false;
                    for (const float u : {0.08f, 0.18f, 0.3f})
                    {
                        const glm::vec3 up = glm::mix(at, m_position, u);
                        // Measured from the ground there
                        const float legOver = footY - world.ground(up.x, up.z) + m_bodyHeight * 0.85f * (u / 0.35f);
                        through = through || world.builtUp(up.x, up.z) > legOver - 1.5f;
                    }
                    if (through)
                    {
                        continue;
                    }
                }
                at.y = footY;
                const float slope = std::abs(world.ground(at.x + 2.0f, at.z) - world.ground(at.x - 2.0f, at.z)) +
                                    std::abs(world.ground(at.x, at.z + 2.0f) - world.ground(at.x, at.z - 2.0f));
                const float score = -std::abs(turn) * 4.0f - std::abs(far - 1.0f) * 6.0f - (built > 0.0f ? 0.0f : slope * 0.6f);
                if (score > best && (!world.roofed || !world.roofed(at + glm::vec3(0.0f, 1.0f, 0.0f))))
                {
                    best = score;
                    found = at;
                }
            }
        }
        if (best > -1.0e8f)
        {
            return found;
        }
    }
    glm::vec3 foot = m_position + facing * (out * spread) + ahead;
    for (int tries = 0; tries < 6; ++tries)
    {
        foot.y = world.ground ? world.ground(foot.x, foot.z) : m_position.y;
        if (!world.roofed || !world.roofed(foot + glm::vec3(0.0f, 1.0f, 0.0f)))
        {
            break;
        }
        foot += facing * (out * 4.0f);
    }
    return foot;
}

void Giant::AnimateWalker(const GiantWorld& world, float time, float dt)
{
    const glm::quat turn = Yawed(m_yaw);
    const bool dead = m_mode == Mode::Dead;
    const float speed = dead || m_frozen ? 0.0f : glm::length(glm::vec2(m_velocity.x, m_velocity.z));
    const float stride = m_bodyHeight * 0.32f;
    // Quicker steps the faster it goes
    const float stepTime = std::clamp(stride / std::max(speed, 0.5f) * 0.55f, 0.55f, 1.3f) * std::sqrt(m_bodyHeight / 25.0f);
    const glm::vec3 pace{m_velocity.x, 0.0f, m_velocity.z};
    // How fast it is turning, and its feet put down for where that will have it
    m_turning += (std::clamp(m_yawSet ? Wrap(m_yaw - m_yawWas) / std::max(dt, 1e-3f) : 0.0f, -1.0f, 1.0f) - m_turning) * std::min(dt * 3.0f, 1.0f);
    m_yawWas = m_yaw;
    m_yawSet = true;
    const auto round = [&](float seconds) { return std::clamp(m_turning * seconds, -0.6f, 0.6f); };
    m_twistLeast = m_twistMost = 0.0f;
    // The leg it stamps with: the nearest whose neighbours are both down
    if (m_mode != Mode::Strike || HasStrands())
    {
        m_stamping = -1;
    }
    else if (m_stamping < 0)
    {
        float nearest = 1.0e9f;
        for (size_t k = 0; k < m_legs.size(); ++k)
        {
            const size_t many = m_legs.size();
            const bool alone = m_legs[(k + 1) % many].step >= 0.0f || m_legs[(k + many - 1) % many].step >= 0.0f;
            const float d = Flat(m_legs[k].foot, m_strikeAt) + (alone ? m_bodyHeight : 0.0f);
            if (d < nearest)
            {
                nearest = d;
                m_stamping = static_cast<int>(k);
            }
        }
    }
    const int reaching = m_stamping;
    // Its feet: about half at a time, never two side by side
    int stepping = 0;
    for (const Leg& leg : m_legs)
    {
        stepping += leg.step >= 0.0f ? 1 : 0;
    }
    float lag = 0.0f;
    const int atOnce = std::max(1, static_cast<int>(m_legs.size()) / 2);
    const size_t count = m_legs.size();
    // A foot stands while the others take their turns, set down as far ahead of its hip as it is let fall behind
    const float stands = stepTime * std::max(static_cast<float>(count) / static_cast<float>(atOnce) - 1.0f, 0.8f) * 1.15f;
    const float half = std::min(speed * stands * 0.5f, stride * 0.7f);
    const glm::vec3 going = speed > 0.05f ? pace / speed : glm::vec3(0.0f);
    for (size_t k = 0; k < count && !dead; ++k)
    {
        Leg& leg = m_legs[k];
        if (static_cast<int>(k) == reaching)
        {
            continue;
        }
        if (leg.step >= 0.0f)
        {
            leg.step += dt / std::max(leg.duration, 0.1f);
            const float s = std::min(leg.step, 1.0f);
            // It comes down where it is wanted by then, not where that was as it was lifted
            if (s < 0.7f)
            {
                const glm::vec3 now = FootFor(world, k, pace * ((1.0f - s) * leg.duration) + going * half, round((1.0f - s) * leg.duration + stands * 0.5f));
                if (Flat(now, leg.to) < stride * 0.9f && std::abs(now.y - leg.to.y) < m_bodyHeight * 0.08f)
                {
                    const float turnTo = std::min(dt * 4.0f, 1.0f);
                    leg.to.x += (now.x - leg.to.x) * turnTo;
                    leg.to.z += (now.z - leg.to.z) * turnTo;
                    const bool onGround = world.ground && std::abs(leg.to.y - world.ground(leg.to.x, leg.to.z)) < 1.5f;
                    leg.to.y = onGround ? world.ground(leg.to.x, leg.to.z) : leg.to.y + (now.y - leg.to.y) * turnTo;
                }
            }
            // Up off its toes, swung through, and set down hard
            const float over = std::clamp((s - 0.1f) / 0.84f, 0.0f, 1.0f);
            const float eased = over * over * over * (over * (over * 6.0f - 15.0f) + 10.0f);
            const float up = std::sin(std::pow(s, 0.78f) * glm::pi<float>());
            leg.foot = glm::mix(leg.from, leg.to, eased) + glm::vec3(0.0f, up * std::max(leg.arc, m_bodyHeight * 0.1f), 0.0f);
            const float curls = s < 0.16f ? -0.3f * (s / 0.16f) : glm::mix(-0.3f, 0.72f, glm::smoothstep(0.16f, 0.42f, s)) - 1.05f * glm::smoothstep(0.66f, 0.95f, s);
            leg.curl += (curls - leg.curl) * std::min(dt * 14.0f, 1.0f);
            if (leg.step >= 1.0f)
            {
                leg.step = -1.0f;
                leg.down = 0.0f;
                leg.foot = leg.to;
                if (m_footfalls.size() < 16)
                {
                    m_footfalls.push_back(leg.foot);
                }
                m_dipSpeed -= m_bodyHeight * 0.05f;
            }
            continue;
        }
        leg.down += dt;
        // Its toes flat again as its weight comes on them, giving a little
        leg.curl += (0.16f * std::exp(-leg.down * 5.0f) * std::sin(std::min(leg.down * 9.0f, glm::pi<float>())) - leg.curl) * std::min(dt * 11.0f, 1.0f);
        const glm::vec3 rests = FootFor(world, k, glm::vec3(0.0f), 0.0f);
        const glm::vec3 off{rests.x - leg.foot.x, 0.0f, rests.z - leg.foot.z};
        const float behind = glm::length(off);
        const float fallen = glm::dot(off, going);
        const float aside = glm::length(off - going * fallen);
        lag = std::max(lag, behind / std::max(stride, 0.5f));
        // Holding still, it holds still on its feet set under it
        if (m_frozen && behind < stride * 0.45f)
        {
            continue;
        }
        const bool neighbourUp = m_legs[(k + 1) % count].step >= 0.0f || m_legs[(k + count - 1) % count].step >= 0.0f;
        const bool due = speed > 0.3f ? fallen > half * 0.92f || aside > stride * 0.45f || fallen < -half - stride * 0.5f : behind > stride * 0.35f;
        // Not let fall more than a little over a stride behind before it is taken
        bool twisted = false;
        {
            const glm::vec3 hipWay = Yawed(m_yaw) * leg.stance;
            const glm::vec3 footWay{leg.foot.x - m_position.x, 0.0f, leg.foot.z - m_position.z};
            if (glm::length(hipWay) > 1e-3f && glm::length(footWay) > 1e-3f)
            {
                const float twist = std::atan2(hipWay.z * footWay.x - hipWay.x * footWay.z, glm::dot(hipWay, footWay));
                m_twistLeast = std::min(m_twistLeast, twist);
                m_twistMost = std::max(m_twistMost, twist);
                twisted = std::abs(twist) > glm::radians(26.0f);
            }
        }
        const bool overdue = behind > half + stride * 0.75f || (twisted && behind > stride * 0.3f);
        // Its weight on it a while before it is taken up again
        const bool canLift = stepping < static_cast<int>(count) - 2 && leg.down > stepTime * (overdue ? 0.3f : 0.6f);
        if (((due && stepping < atOnce && !neighbourUp) || overdue) && canLift)
        {
            leg.from = leg.foot;
            leg.to = FootFor(world, k, pace * stepTime + going * half, round(stepTime + stands * 0.5f));
            leg.step = 0.0f;
            // Lifted clear over anything built that the foot swings across
            leg.arc = 0.0f;
            if (world.builtUp)
            {
                for (const float u : {0.25f, 0.5f, 0.75f})
                {
                    const glm::vec3 p = glm::mix(leg.from, leg.to, u);
                    const float built = world.builtUp(p.x, p.z);
                    if (built > 0.0f)
                    {
                        const float under = glm::mix(leg.from.y, leg.to.y, u);
                        leg.arc = std::max(leg.arc, built - under + 3.0f);
                    }
                }
                leg.arc = std::min(leg.arc, m_bodyHeight * 0.4f);
            }
            leg.duration = stepTime * (1.0f + (std::max(leg.arc - m_bodyHeight * 0.1f, 0.0f) + std::abs(leg.to.y - leg.from.y)) / std::max(m_bodyHeight * 0.2f, 1.0f));
            ++stepping;
        }
    }
    m_lag = dead ? 0.0f : lag;
    if (reaching >= 0)
    {
        Leg& leg = m_legs[static_cast<size_t>(reaching)];
        const glm::vec3 ground = glm::vec3(m_strikeAt.x, world.ground ? world.ground(m_strikeAt.x, m_strikeAt.z) : m_strikeAt.y, m_strikeAt.z);
        const glm::vec3 hip = m_position + turn * leg.hip;
        const float wound = m_strike * kStrikeAll / kStrikeWindup;
        const glm::vec3 raised = glm::vec3(glm::mix(hip.x, ground.x, 0.62f), std::max(ground.y, m_position.y) + m_bodyHeight * 0.42f, glm::mix(hip.z, ground.z, 0.62f));
        float quick = 0.0f;
        glm::vec3 wanted = raised;
        float toes = 0.0f;
        if (wound < 0.76f)
        {
            // Peeled up off its toes, drawn up over them, and held there shaking
            quick = glm::mix(1.2f, 4.5f, glm::smoothstep(0.0f, 0.45f, wound));
            const float hangs = glm::smoothstep(0.5f, 0.7f, wound);
            wanted += glm::vec3(std::sin(time * 23.0f), std::sin(time * 31.0f) + 6.0f, std::sin(time * 27.0f)) * (m_bodyHeight * 0.0022f * hangs);
            toes = glm::mix(-0.3f, 0.75f, glm::smoothstep(0.05f, 0.35f, wound)) - 1.15f * glm::smoothstep(0.6f, 0.76f, wound);
            m_rear += (0.13f - m_rear) * std::min(dt * 2.2f, 1.0f);
        }
        else if (wound < 1.0f)
        {
            // Down, faster and faster, its weight going with it
            const float fall = (wound - 0.76f) / 0.24f;
            wanted = glm::mix(raised, ground, std::pow(fall, 2.4f));
            quick = glm::mix(12.0f, 70.0f, fall);
            toes = -0.4f;
            m_rear += (-0.1f - m_rear) * std::min(dt * 5.0f, 1.0f);
        }
        else
        {
            // Ground down into where it landed, then its weight taken off it
            const float since = (m_strike - kStrikeWindup / kStrikeAll) * kStrikeAll;
            const float grind = glm::smoothstep(0.25f, 0.5f, since) * (1.0f - glm::smoothstep(0.95f, 1.25f, since));
            const glm::vec3 across = turn * glm::vec3(1.0f, 0.0f, 0.0f);
            wanted = ground - glm::vec3(0.0f, m_legThick * 0.22f * (1.0f - glm::smoothstep(1.1f, 1.6f, since)), 0.0f) + across * (grind * std::sin(since * 9.0f) * m_legThick * 0.35f);
            quick = 45.0f;
            toes = 0.3f * std::exp(-since * 6.0f) + 0.12f * grind * std::sin(since * 9.0f);
            m_rear += (-0.13f * (1.0f - glm::smoothstep(0.5f, 1.3f, since)) - m_rear) * std::min(dt * 9.0f, 1.0f);
            if (leg.down > 0.0f)
            {
                leg.down = 0.0f;
                m_dipSpeed -= m_bodyHeight * 0.3f;
            }
        }
        leg.down = wound < 1.0f ? 1.0f : leg.down;
        leg.foot = glm::mix(leg.foot, wanted, 1.0f - std::exp(-dt * quick));
        leg.curl += (toes - leg.curl) * std::min(dt * 14.0f, 1.0f);
        leg.step = -1.0f;
        leg.from = leg.to = leg.foot;
    }
    else
    {
        m_rear += (0.0f - m_rear) * std::min(dt * 2.0f, 1.0f);
    }

    // Its weight
    SpringTo(m_dip, m_dipSpeed, 0.0f, 30.0f, 7.0f, dt);
    glm::vec2 leanWanted{0.0f};
    float feetY = 0.0f;
    for (const Leg& leg : m_legs)
    {
        const bool raised = reaching >= 0 && &leg == &m_legs[static_cast<size_t>(reaching)];
        feetY += raised ? (world.ground ? world.ground(leg.foot.x, leg.foot.z) : m_position.y) : leg.step < 0.0f ? leg.foot.y : leg.to.y;
        if (leg.step >= 0.0f)
        {
            const glm::vec3 out = glm::normalize(leg.stance + glm::vec3(1e-4f));
            leanWanted += glm::vec2(out.z, -out.x) * 0.04f;
        }
    }
    m_lean += (leanWanted - m_lean) * std::min(dt * 2.0f, 1.0f);
    feetY /= static_cast<float>(std::max<size_t>(m_legs.size(), 1));
    m_bob += dt * speed / std::max(stride, 0.5f) * glm::pi<float>();
    const bool low = m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold;
    m_peek += (m_peekWanted - m_peek) * std::min(dt * 0.6f, 1.0f);
    m_stoop += ((m_mode == Mode::Feel ? 0.3f : low ? 0.16f : 0.0f) - m_stoop) * std::min(dt * 1.5f, 1.0f);
    const float crouch = std::max(m_stoop, 0.5f * m_peek);
    float wantY = feetY + m_bodyHeight * (1.0f - crouch);
    // Over a building, its belly kept clear of the roof under it
    if (world.roof)
    {
        float under = -1.0e9f;
        for (const glm::vec3& at : {glm::vec3(0.0f), glm::vec3(m_bodyRadii.x, 0.0f, 0.0f), glm::vec3(-m_bodyRadii.x, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, m_bodyRadii.z),
                                    glm::vec3(0.0f, 0.0f, -m_bodyRadii.z)})
        {
            const glm::vec3 p = m_position + turn * at;
            under = std::max(under, world.roof(p.x, p.z));
        }
        if (under > -1.0e8f)
        {
            wantY = std::max(wantY, under + m_bodyRadii.y * 1.3f + 2.0f);
        }
    }
    // Never higher than its legs reach from where its feet are down
    {
        float most = 1.0e9f;
        for (const Leg& leg : m_legs)
        {
            if (reaching >= 0 && &leg == &m_legs[static_cast<size_t>(reaching)])
            {
                continue;
            }
            const glm::vec3 foot = leg.step < 0.0f ? leg.foot : leg.to;
            const glm::vec3 hipOff = turn * leg.hip;
            const float across = glm::length(glm::vec2(foot.x - (m_position.x + hipOff.x), foot.z - (m_position.z + hipOff.z)));
            const float reach = (leg.upper + leg.lower) * 0.96f;
            most = std::min(most, foot.y + std::sqrt(std::max(reach * reach - across * across, reach * reach * 0.04f)) - hipOff.y);
        }
        // Eased in its own right
        m_reachCap = m_reachCap < -1.0e8f ? most : m_reachCap + (most - m_reachCap) * std::min(dt * 2.0f, 1.0f);
        wantY = std::min(wantY, m_reachCap);
    }
    // Dead, it is a ragdoll
    if (!dead)
    {
        m_bodyY += (wantY - m_bodyY) * std::min(dt * 1.5f, 1.0f);
    }
    glm::vec3 body = glm::vec3(m_position.x, m_bodyY + m_dip, m_position.z);
    const float pitch = std::max(low ? 0.16f : 0.0f, 0.35f * m_peek) + m_lean.x - m_rear;
    glm::quat bodyTurn = turn * glm::angleAxis(-pitch, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(m_lean.y, glm::vec3(0.0f, 0.0f, 1.0f));

    const auto part = [&](const glm::vec3& at, const glm::quat& rotation) { return glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(rotation); };
    m_skinning[0] = part(body, bodyTurn);
    // Breathing: its body swelling and easing, slow, deeper as it hunts
    if (!dead)
    {
        const float deep = m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold ? 0.03f : m_frozen ? 0.0f : 0.015f;
        const float swell = 1.0f + deep * std::sin(time * (m_mode == Mode::Hunt ? 0.9f : 0.45f) + static_cast<float>(m_seed % 17u));
        m_skinning[0] = m_skinning[0] * glm::scale(glm::mat4(1.0f), glm::vec3(swell, 1.0f + (swell - 1.0f) * 0.7f, 1.0f));
    }

    // Its legs, from their hips to their feet, bent at the knee up and out
    for (size_t k = 0; k < m_legs.size(); ++k)
    {
        const Leg& leg = m_legs[k];
        const glm::vec3 hip = body + bodyTurn * leg.hip;
        // Its foot flat to the ground it is on, the toes hanging as it is lifted
        const float ankle = m_legThick * kAnkle;
        glm::vec3 level{0.0f, 1.0f, 0.0f};
        if (world.ground && std::abs(world.ground(leg.foot.x, leg.foot.z) - leg.foot.y) < 1.5f)
        {
            const float span = m_legThick * 2.0f;
            const glm::vec3 slope{world.ground(leg.foot.x - span, leg.foot.z) - world.ground(leg.foot.x + span, leg.foot.z), 2.0f * span,
                                  world.ground(leg.foot.x, leg.foot.z - span) - world.ground(leg.foot.x, leg.foot.z + span)};
            level = glm::normalize(slope);
        }
        const glm::vec3 toFoot = leg.foot + level * ankle - hip;
        const float d = glm::length(toFoot);
        // Drawn out a little sooner than hung short of the ground
        const float most = (leg.upper + leg.lower - ankle) * 0.985f;
        const float drawn = std::clamp(d / most, 1.0f, 1.3f);
        const glm::vec3 along = d > 1e-4f ? toFoot / d : glm::vec3(0.0f, -1.0f, 0.0f);
        const float a = leg.upper * drawn;
        const float b = (leg.lower - ankle) * drawn;
        const float x = (a * a - b * b + d * d) / (2.0f * std::max(d, 1e-3f));
        const float rise = std::sqrt(std::max(a * a - x * x, 0.0f));
        const glm::vec3 out = glm::normalize(turn * glm::vec3(leg.stance.x - leg.hip.x, 0.0f, leg.stance.z - leg.hip.z) + glm::vec3(1e-4f));
        glm::vec3 bend = glm::vec3(0.0f, 1.0f, 0.0f) + out * 0.5f;
        bend = glm::normalize(bend - along * glm::dot(bend, along));
        glm::vec3 front = bend;
        glm::vec3 knee = hip + along * x + bend * rise;
        if (world.ground)
        {
            const float clear = world.ground(knee.x, knee.z) + m_bodyHeight * 0.03f;
            if (knee.y < clear)
            {
                const glm::vec3 up = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) - along * along.y + glm::vec3(0.0f, 1e-4f, 0.0f));
                const glm::vec3 lifted = hip + along * x + up * rise;
                front = lifted.y > knee.y ? up : front;
                knee = lifted.y > knee.y ? lifted : knee;
                knee.y = std::max(knee.y, clear);
            }
        }
        const glm::mat4 length = glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, drawn, 1.0f));
        m_skinning[2 + 2 * k] = part(hip, LegFrame(knee - hip, front)) * length;
        m_skinning[3 + 2 * k] = part(knee, LegFrame(hip + toFoot - knee, front)) * length;
        const float lifted = leg.step >= 0.0f ? std::sin(std::min(leg.step, 1.0f) * glm::pi<float>()) : 0.0f;
        const glm::vec3 down = glm::normalize(glm::mix(-level, glm::normalize(hip + toFoot - knee), 0.7f * lifted));
        const glm::mat4 sole = part(hip + toFoot, LegFrame(down, out));
        m_skinning[static_cast<size_t>(FootBone(k))] = sole;
        for (int toe = 0; toe < kToes; ++toe)
        {
            // Turned down about its joint
            const glm::vec3 axis = glm::cross(ToeWay(toe), glm::vec3(0.0f, 1.0f, 0.0f));
            const float own = leg.curl * (toe == 0 ? 0.8f : toe == 1 ? 1.0f : 0.88f);
            m_skinning[static_cast<size_t>(ToeBone(k, toe))] = glm::rotate(glm::translate(sole, ToeJoint(toe)), own, axis);
        }
    }

    // Its head, turned (and lowered) towards what it looks at, slowly
    const glm::vec3 neck = body + bodyTurn * m_neck;
    glm::vec3 look = m_lookAt - neck;
    if (glm::length(look) < 0.5f)
    {
        look = bodyTurn * glm::vec3(0.0f, 0.0f, -1.0f);
    }
    // Never turned round further than its neck lets it
    {
        const glm::vec3 local = glm::inverse(bodyTurn) * glm::normalize(look);
        float yaw = std::atan2(local.x, -local.z);
        float lift = std::asin(std::clamp(local.y, -1.0f, 1.0f));
        yaw = std::clamp(yaw, -1.2f, 1.2f);
        lift = std::clamp(lift, -1.2f, 0.5f);
        look = bodyTurn * glm::vec3(std::sin(yaw) * std::cos(lift), std::sin(lift), -std::cos(yaw) * std::cos(lift));
    }
    const glm::quat wanted = glm::quatLookAtRH(glm::normalize(look), glm::vec3(0.0f, 1.0f, 0.0f));
    m_headTurn = glm::slerp(m_headTurn, wanted, std::min(dt * 1.4f, 1.0f));
    m_skinning[1] = part(neck, m_headTurn);
    // Its jaw: hanging a little open as it breathes, working as it hunts
    if (m_jawBone > 0 && m_jawBone < static_cast<int>(m_skinning.size()))
    {
        float open = 0.04f + 0.03f * std::sin(time * 0.5f + static_cast<float>(m_seed % 13u));
        if (dead)
        {
            open = 0.35f;
        }
        else if (m_mode == Mode::Strike)
        {
            open = m_strike < 0.6f ? 0.65f : 0.15f;
        }
        else if (m_mode == Mode::Hold)
        {
            open = m_eats ? 0.45f + 0.4f * std::sin(time * 5.0f) : 0.25f;
        }
        else if (m_mode == Mode::Hunt || m_mode == Mode::Approach)
        {
            open = 0.18f + 0.1f * std::sin(time * 1.2f + static_cast<float>(m_seed % 7u));
        }
        else if (m_mode == Mode::Notice || m_frozen)
        {
            open = 0.02f; // shut: holding still
        }
        m_gape += (open - m_gape) * std::min(dt * 3.0f, 1.0f);
        m_skinning[static_cast<size_t>(m_jawBone)] = m_skinning[1] * glm::translate(glm::mat4(1.0f), m_jawHinge) *
                                                      glm::rotate(glm::mat4(1.0f), -std::max(m_gape, 0.0f) * 0.7f, glm::vec3(1.0f, 0.0f, 0.0f)) *
                                                      glm::translate(glm::mat4(1.0f), -m_jawHinge);
    }
    m_head = neck + m_headTurn * glm::vec3(0.0f, 0.0f, -m_bodyHeight * 0.06f);

    // Holding somebody
    m_holdWanted = m_head + m_headTurn * glm::vec3(0.0f, -m_bodyHeight * 0.05f, -m_bodyHeight * 0.05f) - glm::vec3(0.0f, 2.2f, 0.0f);
    // Throwing it (Think)
    if (m_lowering)
    {
        const float ground = world.ground ? world.ground(m_position.x, m_position.z) : m_position.y;
        const float drawn = m_throwSince >= 0.0f ? time - m_throwSince : 0.0f;
        const glm::vec3 local = drawn < kThrowWindup ? glm::vec3(m_bodyHeight * 0.3f, 0.0f, m_bodyHeight * 0.1f)
                                                     : glm::vec3(-m_bodyHeight * 0.1f, 0.0f, -m_bodyHeight * 0.4f);
        const glm::vec3 at = m_position + Yawed(m_yaw) * local;
        const float high = drawn < kThrowWindup ? std::min(m_bodyHeight * 0.7f, 26.0f) : std::min(m_bodyHeight * 0.25f, 7.0f);
        m_holdWanted = glm::vec3(at.x, ground + high, at.z);
    }
    // Taken from just inside a building
    // Not lifted until they are out of there
    if (m_mode == Mode::Hold && m_reachingIn && time > m_pullOutUntil - 0.3f && time < m_modeSince + 6.0f && world.roofed && world.roofed(m_holdPoint + glm::vec3(0.0f, kHeldUp, 0.0f)))
    {
        m_pullOutUntil = time + 0.3f;
    }
    if (m_mode == Mode::Hold && time < m_pullOutUntil)
    {
        // Out the way they came in, round every corner of it
        const glm::vec3 out = m_feelTrail.empty() ? glm::normalize(glm::vec3(m_reachDoor.x - m_reachInside.x, 0.0f, m_reachDoor.z - m_reachInside.z) + glm::vec3(1e-4f, 0.0f, 0.0f)) : m_feelOut;
        m_holdWanted = m_feelTrail.size() > 2 ? m_feelTrail[m_feelTrail.size() - 2] - glm::vec3(0.0f, kHeldUp, 0.0f) : m_reachDoor + out * 2.5f + glm::vec3(0.0f, 1.0f, 0.0f);
    }
    if (m_mode == Mode::Hold)
    {
        const bool flinging = m_lowering && m_throwSince >= 0.0f && time - m_throwSince >= kThrowWindup;
        const glm::vec3 moved = (m_holdWanted - m_holdPoint) * std::min(dt * (flinging ? 7.0f : time < m_pullOutUntil ? 3.0f : m_lowering ? 2.2f : 0.9f), 1.0f);
        const glm::vec3 middle{0.0f, kHeldUp, 0.0f};
        const bool outside = world.slide && time >= m_pullOutUntil;
        const glm::vec3 to = outside ? world.slide(m_holdPoint + middle, m_holdPoint + middle + moved, 0.7f) - middle : m_holdPoint + moved;
        // Stopped by something it cannot be drawn round
        const bool stopped = glm::length(moved) > 0.3f * dt && glm::distance(to, m_holdPoint) < 0.25f * glm::length(moved);
        m_heldBack = stopped ? m_heldBack + dt : std::max(m_heldBack - dt, 0.0f);
        m_holdPoint = to;
        m_holdPoint.y = world.ground ? std::max(m_holdPoint.y, world.ground(m_holdPoint.x, m_holdPoint.z) + 0.05f) : m_holdPoint.y;
    }
    else if (m_holding < 0)
    {
        m_holdPoint = m_strikeAt;
    }

    // Its arms: hanging folded, drifting, a finger's twitch now and then, and out before it as it hunts
    m_armsOut += ((low ? 1.0f : 0.0f) - m_armsOut) * std::min(dt * 0.8f, 1.0f);
    for (size_t k = 0; k < m_arms.size(); ++k)
    {
        const Arm& arm = m_arms[k];
        const float still = dead || m_frozen ? 0.0f : 1.0f;
        const float twitch = std::pow(std::max(std::sin(time * 0.43f + arm.phase * 3.0f), 0.0f), 60.0f) * std::sin(time * 17.0f);
        const float swing = still * (0.07f * std::sin(time * 0.6f + arm.phase) + 0.09f * twitch) + 0.5f * m_armsOut;
        const float wide = still * 0.05f * std::sin(time * 0.43f + arm.phase * 1.7f) + 0.22f * m_armsOut;
        m_skinning[static_cast<size_t>(ArmBone(k))] = m_skinning[0] * glm::translate(glm::mat4(1.0f), arm.shoulder) *
                                                       glm::rotate(glm::mat4(1.0f), arm.side * wide, glm::vec3(0.0f, 0.0f, 1.0f)) *
                                                       glm::rotate(glm::mat4(1.0f), swing, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::translate(glm::mat4(1.0f), -arm.shoulder);
    }

    // Dead: a ragdoll, its pieces where the physics has them
    if (dead)
    {
        PoseDeadWalker(world, dt);
    }
    else
    {
        KeepLiving(dt);
    }

    for (size_t k = 0; k < m_legs.size(); ++k)
    {
        m_skinning[static_cast<size_t>(HipBone(k))] = m_skinning[0] * m_legs[k].rest;
    }

    // The one mesh, posed
    const glm::vec3 origin = m_position;
    const auto draw = [&](MeshHandle mesh, Entity entity, const MeshData& rest, const std::vector<SkinWeights>& weights, std::vector<MeshVertex>& out)
    {
        if (!mesh.IsValid() || rest.vertices.empty())
        {
            return;
        }
        AABB bounds;
        SkinMesh(rest, weights, m_skinning, out, bounds);
        for (MeshVertex& vertex : out)
        {
            vertex.position -= origin;
        }
        bounds.min -= origin;
        bounds.max -= origin;
        m_meshes.UpdateDynamic(mesh, out, bounds);
        if (Transform* transform = entity.IsValid() ? m_scene.GetTransform(entity) : nullptr)
        {
            transform->position = origin;
            transform->rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            transform->scale = glm::vec3(1.0f);
        }
    };
    draw(m_skinMesh, m_skinEntity, m_rest, m_weights, m_skinned);
    draw(m_glowMesh, m_glowEntity, m_glowRest, m_glowWeights, m_glowSkinned);
    TurnEyes(time, dt);
    draw(m_eyeMesh, m_eyeEntity, m_eyeRest, m_eyeWeights, m_eyeSkinned);
    draw(m_lidMesh, m_lidEntity, m_lidRest, m_lidWeights, m_lidSkinned);

    if (dead)
    {
        // Off its hull where that lies
        body = glm::vec3(m_skinning[0][3]);
        bodyTurn = glm::quat_cast(glm::mat3(Unscaled(m_skinning[0])));
    }
    MoveStrands(world, time, dt, body, bodyTurn, origin);

    // What rounds find
    for (const BoneBox& box : m_boxes)
    {
        const glm::mat4& bone = m_skinning[static_cast<size_t>(box.bone)];
        Transform transform;
        transform.position = glm::vec3(bone[3]);
        transform.rotation = glm::quat_cast(glm::mat3(Unscaled(bone)));
        m_physics.SetTransform(box.body, transform);
    }
}

// The leviathan

void Giant::BuildSwimmer(MeshLibrary& meshes)
{
    SeededRandom random = SwimmerStream(m_seed);
    // A serpent always, of one of its kinds
    m_form = FormOf(random);
    m_way = static_cast<Way>(((m_seed * 2654435761u) >> 20) % static_cast<uint32_t>(Way::Count));
    PickHide(m_form == Form::Starved || m_form == Form::Eel || m_form == Form::Gulper || m_form == Form::Ribbon);
    enum class Head { Snake, Long, Wide, Fanged };
    const Head skull = static_cast<Head>(std::min(static_cast<int>(random.Unit() * 4.0f), 3));
    const bool horned = random.Unit() < 0.4f;
    // Really big, some of them
    const float L = 30.0f + 110.0f * std::pow(random.Unit(), 2.0f);
    m_size = L;
    m_speed = 3.2f + L * 0.03f;
    m_maxHealth = 1500.0f + 90.0f * L;
    m_health = m_maxHealth;
    m_spineBones = 18;
    const int N = m_spineBones;
    // How thick it is, by its kind and its own
    const float R = L * (m_form == Form::Armoured ? random.Range(0.055f, 0.07f)
                         : m_form == Form::Eel ? random.Range(0.035f, 0.045f) : m_form == Form::Broad ? random.Range(0.05f, 0.06f) : random.Range(0.042f, 0.056f));
    const glm::vec2 squash = m_form == Form::Eel      ? glm::vec2(0.72f, 1.15f)
                             : m_form == Form::Ribbon ? glm::vec2(0.5f, 1.45f)
                             : m_form == Form::Broad  ? glm::vec2(1.5f, 0.68f)
                                                      : glm::vec2(1.0f);
    const float rings = std::floor(random.Range(18.0f, 30.0f) * (m_form == Form::Armoured ? 0.7f : 1.0f));
    const float groove = m_form == Form::Armoured ? 0.16f : m_form == Form::Starved ? 0.03f : m_form == Form::Gulper || m_form == Form::Broad ? 0.045f : random.Range(0.08f, 0.13f);
    const bool crest = m_form == Form::Serpent && random.Unit() < 0.6f;
    const float bumps = 0.05f;
    const uint32_t grain = m_seed * 31u + 7u;
    const float grand = m_form == Form::Gulper ? 1.45f : m_form == Form::Ribbon ? 0.8f : 1.0f; // Its skull against its body
    const float head = L * random.Range(0.12f, 0.15f) * (m_form == Form::Gulper ? 1.3f : 1.0f);
    m_headLength = head;
    // How closely its body and its head are sampled, and the thinnest thing each can hold
    const float cell = std::max(L / 150.0f, 0.2f);
    const float fine = std::max(head / 60.0f, 0.05f);
    const auto thin = [&](float r, float z) { return std::max(r, (z < head * 1.2f ? fine : cell) * 0.95f); };
    const float skullW = R * random.Range(0.85f, 1.0f) * (m_form == Form::Ribbon ? 0.62f : m_form == Form::Gulper ? 1.35f : m_form == Form::Broad ? 1.2f : 1.0f);
    const float snout = skull == Head::Long ? random.Range(1.7f, 2.3f) : skull == Head::Fanged ? random.Range(0.5f, 0.75f) : random.Range(0.8f, 1.2f);
    const auto body = [&](float t)
    {
        // Drawn in within its skull, so nothing of it stands up through that
        const float neck = 0.3f + 0.42f * glm::smoothstep(0.1f * head / L, 0.85f * head / L, t) + 0.28f * glm::smoothstep(head / L, head / L + 0.08f, t);
        // A gulper's falls away to a whip behind its throat
        const float whip = m_form == Form::Gulper ? 1.0f - 0.6f * glm::smoothstep(1.2f * head / L, 2.6f * head / L, t) : 1.0f;
        return R * neck * whip * (1.0f - 0.86f * std::pow(std::clamp(t, 0.0f, 1.0f), 1.5f));
    };
    const auto ringed = [&](float t)
    {
        const float r = std::fmod(std::max(t - head / L, 0.0f) * rings, 1.0f);
        const float swell = m_form == Form::Armoured ? std::pow(1.0f - r, 0.6f) : std::pow(std::sin(glm::pi<float>() * r), 0.5f);
        return body(t) * (1.0f - groove + groove * swell);
    };
    m_radius.resize(static_cast<size_t>(N));
    for (int k = 0; k < N; ++k)
    {
        m_radius[static_cast<size_t>(k)] = std::max({body(static_cast<float>(k) / static_cast<float>(N - 1)), k < 3 ? R * 0.7f : 0.0f, 0.4f});
    }
    // The face, a serpent's
    const float mouthY = -0.2f * R;
    const float mouthFront = -0.35f * head * snout;
    const float mouthBack = (skull == Head::Wide ? 0.95f : 0.75f) * head;
    const glm::vec3 mouthHalf{skullW * 1.2f, 0.045f * R, (mouthBack - mouthFront) * 0.5f};
    const auto along = [&](float z) { return std::clamp((z - mouthFront) / std::max(mouthBack - mouthFront, 1.0e-3f), 0.0f, 1.0f); };
    const auto skullHalfWidth = [&](float z)
    {
        // The skull's width at a point along it
        const float u = along(z);
        return skullW * (skull == Head::Long   ? 0.24f + 0.76f * glm::smoothstep(0.5f, 1.0f, u) + 0.05f * std::exp(-u * u * 90.0f)
                         : skull == Head::Wide ? 0.62f + 0.5f * std::pow(u, 0.5f)
                                               : 0.42f + 0.58f * std::pow(u, 0.6f));
    };
    // How high its skull stands over the mouth line
    const auto skullHigh = [&](float z)
    {
        const float u = along(z);
        return R * grand * (skull == Head::Long     ? 0.19f + 0.53f * std::pow(u, 2.2f)
                    : skull == Head::Wide   ? 0.2f + 0.42f * u
                    : skull == Head::Fanged ? 0.48f + 0.28f * std::pow(u, 0.6f)
                                            : 0.3f + 0.42f * std::pow(u, 0.75f));
    };
    const auto jawDeep = [&](float z)
    {
        const float u = along(z);
        // A gulper's hangs in a pouch
        const float pouch = m_form == Form::Gulper ? 1.0f + 0.7f * std::sin(glm::pi<float>() * std::clamp(u * 1.1f, 0.0f, 1.0f)) : 1.0f;
        return R * grand * pouch * (skull == Head::Long ? 0.13f + 0.37f * std::pow(u, 2.0f) : skull == Head::Wide ? 0.13f + 0.3f * u : 0.2f + 0.3f * u);
    };
    const float tipZ = mouthFront - 0.06f * head;
    const float eyeZ = glm::mix(mouthFront, mouthBack, skull == Head::Long ? 0.76f : 0.56f);
    // Two eyes to a side: where each lies on the skull, high under the brow, and which way is out from there
    const auto eyeOn = [&](int k, float side, glm::vec3& out)
    {
        const float z = eyeZ + (k == 0 ? 0.0f : 0.17f * head);
        const float angle = k == 0 ? 0.66f : 0.46f;
        const float w = skullHalfWidth(z);
        const float high = skullHigh(z) * 0.62f;
        out = glm::normalize(glm::vec3(side * std::cos(angle) / w, std::sin(angle) / high, 0.0f));
        return glm::vec3(side * w * std::cos(angle), mouthY + skullHigh(z) * 0.45f + high * std::sin(angle), z);
    };
    std::vector<std::pair<glm::vec3, glm::vec3>> teeth;
    {
        const int count = (skull == Head::Long ? 17 : skull == Head::Wide ? 15 : 10) + static_cast<int>(random.Unit() * 5.0f);
        const float toothLong = (skull == Head::Wide ? 0.27f : skull == Head::Long ? 0.17f : 0.2f) * R;
        for (int i = 0; i < count; ++i)
        {
            const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
            const float z = glm::mix(mouthFront + 0.06f * head, mouthBack - 0.1f * head, u);
            const float x = skullHalfWidth(z) * 0.82f;
            const float longer = 1.0f - 0.35f * u; // Shorter towards the back
            for (const float side : {-1.0f, 1.0f})
            {
                teeth.push_back({glm::vec3(side * x, mouthY + mouthHalf.y + toothLong * 0.4f, z), glm::vec3(side * x, mouthY + mouthHalf.y - toothLong * longer, z)});
                teeth.push_back({glm::vec3(side * x * 0.92f, mouthY - mouthHalf.y - toothLong * 0.4f, z + 0.02f * head),
                                 glm::vec3(side * x * 0.92f, mouthY - mouthHalf.y + toothLong * 0.8f, z + 0.02f * head)});
            }
        }
    }
    const float toothR = 0.04f * R;
    struct Fang
    {
        glm::vec3 base;
        glm::vec3 tip;
        float r;
    };
    std::vector<Fang> fangs;
    {
        const float z = mouthFront + 0.1f * head;
        // The longest ones outside its lips, both ways
        const bool outside = skull == Head::Fanged;
        const float x = skullHalfWidth(z) * (outside ? 0.9f : 0.7f);
        const float longer = skull == Head::Fanged ? 1.7f : skull == Head::Long ? 0.6f : 1.0f;
        const float upper = R * random.Range(0.45f, 0.65f) * longer;
        const float lower = R * random.Range(0.35f, 0.5f) * longer;
        for (const float side : {-1.0f, 1.0f})
        {
            fangs.push_back({glm::vec3(side * x, mouthY + 0.1f * R, z), glm::vec3(side * x * (outside ? 1.2f : 0.9f), mouthY - upper, z + 0.05f * head), 0.07f * R});
            fangs.push_back({glm::vec3(side * x * (outside ? 0.98f : 0.85f), mouthY - 0.1f * R, z + 0.12f * head),
                             glm::vec3(side * x * (outside ? 1.25f : 0.95f), mouthY + lower, z + 0.08f * head), 0.06f * R});
        }
    }
    // Horn down its back, on some
    std::vector<Fang> horn;
    {
        const auto stand = [&](float at, float tall, float lean, float thick)
        {
            const float r = body(at);
            const glm::vec3 base{0.0f, ringed(at) * squash.y * 0.9f, at * L};
            horn.push_back({base, base + glm::vec3(0.0f, r * tall, lean), r * thick});
        };
        if (m_form == Form::Barbed || m_form == Form::Armoured || crest)
        {
            const float tall = m_form == Form::Barbed ? 0.95f : m_form == Form::Armoured ? 0.4f : 0.5f;
            for (float at = head / L + 0.45f / rings; at < 0.93f; at += 1.0f / rings)
            {
                if (at > head * 1.2f / L)
                {
                    stand(at, tall, 0.55f * tall * L / rings, m_form == Form::Armoured ? 0.24f : 0.17f);
                }
            }
        }
        else if (m_form == Form::Dragon)
        {
            for (int i = 0; i < 11; ++i)
            {
                stand((1.1f + 0.24f * static_cast<float>(i)) * head / L, 1.15f - 0.07f * static_cast<float>(i), head * 0.4f, 0.13f);
            }
        }
    }
    // The mouth line, parted right through the front of its snout
    const float slitFront = mouthFront - 0.06f * head - 0.2f * head;
    const glm::vec3 slitMiddle{0.0f, mouthY, (slitFront + mouthBack) * 0.5f};
    const glm::vec3 slitHalf{mouthHalf.x, mouthHalf.y, (mouthBack - slitFront) * 0.5f};
    const auto inMouth = [&](const glm::vec3& p) { return RoundedBox(p - slitMiddle, slitHalf, slitHalf.y * 0.8f); };
    // Inside its mouth
    const auto palate = [&](const glm::vec3& p)
    {
        const float z = std::clamp(p.z, mouthFront, mouthBack);
        const float w = skullHalfWidth(z) * 0.74f;
        const float high = skullHigh(z) * 0.32f;
        const glm::vec2 across{p.x / std::max(w, 1e-3f), (p.y - mouthY) / std::max(high, 1e-3f)};
        const float slice = (glm::length(across) - 1.0f) * std::min(w, high);
        return std::max(slice, std::max(mouthFront + 0.1f * head - p.z, p.z - mouthBack - 0.05f * head));
    };
    const auto trough = [&](const glm::vec3& p)
    {
        const float z = std::clamp(p.z, mouthFront, mouthBack);
        const float w = skullHalfWidth(z) * 0.68f;
        const float deep = jawDeep(z) * 0.38f;
        const glm::vec2 across{p.x / std::max(w, 1e-3f), (p.y - mouthY) / std::max(deep, 1e-3f)};
        const float slice = (glm::length(across) - 1.0f) * std::min(w, deep);
        return std::max(slice, std::max(mouthFront + 0.12f * head - p.z, p.z - mouthBack - 0.05f * head));
    };
    const auto throat = [&](const glm::vec3& p)
    {
        return Sdf::RoundCone(p, glm::vec3(0.0f, mouthY, mouthBack - 0.15f * head), glm::vec3(0.0f, mouthY + 0.05f * R, mouthBack + 0.45f * head),
                              0.28f * R, 0.16f * R);
    };
    constexpr int kSamples = 30;
    const auto field = [&](const glm::vec3& p)
    {
        const float t = std::clamp(p.z / L, 0.0f, 1.0f);
        const glm::vec3 q{p.x / squash.x, p.y / squash.y, p.z};
        float d = 1.0e9f;
        for (int i = 0; i < kSamples; ++i)
        {
            const float a = static_cast<float>(i) / kSamples;
            const float b = static_cast<float>(i + 1) / kSamples;
            if (std::abs(t - (a + b) * 0.5f) > 0.08f && i != 0 && i != kSamples - 1)
            {
                continue;
            }
            d = std::min(d, Sdf::RoundCone(q, glm::vec3(0.0f, 0.0f, a * L), glm::vec3(0.0f, 0.0f, b * L), body(a), body(b)));
        }
        d *= std::min(squash.x, squash.y);
        // The rings: the surface pulled in at each groove
        d += body(t) - ringed(t);
        // The head: a skull, a snout, a lower jaw, a brow over each eye
        if (p.z < head * 1.6f)
        {
            // Swept along it, slice by slice
            const float zc = std::clamp(p.z, tipZ, mouthBack + 0.35f * head);
            // Its snout rounded off over its last fifth
            const float cap = 0.22f * head;
            const float into = std::clamp((p.z - tipZ) / cap, 0.0f, 1.0f);
            const float round = std::sqrt(std::max(1.0f - (1.0f - into) * (1.0f - into), 0.0f));
            const float w = skullHalfWidth(zc) * glm::mix(0.3f, 1.0f, round);
            const float hu = skullHigh(zc) * glm::mix(0.4f, 1.0f, round);
            const float hj = jawDeep(zc) * glm::mix(0.4f, 1.0f, round);
            const glm::vec2 upper{p.x / w, (p.y - (mouthY + hu * 0.45f)) / (hu * 0.62f)};
            float h = (glm::length(upper) - 1.0f) * std::min(w, hu * 0.62f);
            const glm::vec2 lower{p.x / (w * 0.9f), (p.y - (mouthY - hj * 0.45f)) / (hj * 0.7f)};
            h = Sdf::SmoothUnion(h, (glm::length(lower) - 1.0f) * std::min(w * 0.9f, hj * 0.7f), R * 0.05f);
            h = std::max(h, tipZ - 0.02f * head - p.z);
            h = std::max(h, p.z - (mouthBack + 0.35f * head));
            // Its snout's end rounded
            h = Sdf::SmoothUnion(h, Sdf::Ellipsoid(p - glm::vec3(0.0f, mouthY, tipZ + 0.04f * head),
                                                   glm::vec3(skullHalfWidth(tipZ) * 0.8f, (skullHigh(tipZ) + jawDeep(tipZ)) * 0.45f, 0.06f * head)) * 0.8f,
                                 R * 0.03f);
            for (const float side : {-1.0f, 1.0f})
            {
                // Brows: ridges slanting down to the snout over each eye
                const float behind = eyeZ + 0.2f * head;
                const float before = eyeZ - 0.15f * head;
                h = Sdf::SmoothUnion(h, Sdf::RoundCone(p, glm::vec3(side * skullHalfWidth(behind) * 0.52f, mouthY + skullHigh(behind) * 0.98f, behind),
                                                       glm::vec3(side * skullHalfWidth(before) * 0.6f, mouthY + skullHigh(before) * 0.93f, before), 0.11f * R, 0.045f * R),
                                     R * 0.07f);
                // The muscles of its jaw, behind the corners of its mouth
                h = Sdf::SmoothUnion(h, Sdf::Ellipsoid(p - glm::vec3(side * skullW * 0.82f, mouthY + 0.02f * R, mouthBack + 0.25f * head),
                                                       glm::vec3(0.3f * R, 0.3f * R, 0.3f * head)) * 0.8f,
                                     R * 0.12f);
                // Knobs of bone along the brow
                for (int k = 0; k < 3; ++k)
                {
                    const float z = eyeZ - 0.12f * head + 0.14f * head * static_cast<float>(k);
                    h = Sdf::SmoothUnion(h, glm::length(p - glm::vec3(side * skullHalfWidth(z) * 0.5f, mouthY + skullHigh(z) * 0.98f, z)) - 0.075f * R, R * 0.05f);
                }
                if (horned)
                {
                // A horn swept back from behind each brow, and a shorter spine under it
                const glm::vec3 hornRoot{side * skullHalfWidth(mouthBack) * 0.6f, mouthY + skullHigh(mouthBack) * 0.9f, mouthBack - 0.05f * head};
                h = Sdf::SmoothUnion(h, Sdf::RoundCone(p, hornRoot, hornRoot + glm::vec3(side * 0.25f * R, 0.35f * R, 0.55f * head), 0.11f * R, thin(0.025f * R, 0.0f)), R * 0.05f);
                const glm::vec3 spineRoot{side * skullHalfWidth(mouthBack) * 0.9f, mouthY + skullHigh(mouthBack) * 0.45f, mouthBack + 0.05f * head};
                h = Sdf::SmoothUnion(h, Sdf::RoundCone(p, spineRoot, spineRoot + glm::vec3(side * 0.35f * R, 0.1f * R, 0.4f * head), 0.08f * R, thin(0.02f * R, 0.0f)), R * 0.05f);
                }
                // A nostril pit near the snout's end
                h = Sdf::SmoothCut(h, Sdf::Ellipsoid(p - glm::vec3(side * skullHalfWidth(tipZ) * 0.55f, mouthY + skullHigh(tipZ) * 0.9f, tipZ + 0.12f * head),
                                                     glm::vec3(0.018f * R, 0.03f * R, 0.06f * head)) * 0.8f,
                                   0.01f * R);
            }
            // A low ridge down the middle of its skull, plated
            h = Sdf::SmoothUnion(h, Sdf::RoundCone(p, glm::vec3(0.0f, mouthY + skullHigh(eyeZ - 0.2f * head) * 1.02f, eyeZ - 0.2f * head),
                                                   glm::vec3(0.0f, mouthY + skullHigh(mouthBack) * 1.05f, mouthBack + 0.2f * head), 0.05f * R, 0.07f * R),
                                 R * 0.06f);
            // Its ellipsoids' distances only bounds, too long far from them
            d = Sdf::SmoothUnion(d, h * 0.55f, R * 0.14f);
            // The mouth line, the length of its head, and its teeth
            d = Sdf::SmoothCut(d, inMouth(p), 0.03f * R);
            // Its eyes' sockets, under the brow
            for (const float side : {-1.0f, 1.0f})
            {
                for (int k = 0; k < 2; ++k)
                {
                    glm::vec3 out;
                    const glm::vec3 on = eyeOn(k, side, out);
                    const float wide = (k == 0 ? 0.115f : 0.09f) * R;
                    d = Sdf::SmoothCut(d, Sdf::RoundCone(p, on, on + out * (0.2f * R) - glm::vec3(0.0f, 0.0f, 0.04f * head), wide, wide * 0.85f), 0.03f * R);
                }
            }
        }
        // The skin drawn up round the foot of each
        for (const Fang& each : horn)
        {
            if (std::abs(p.z - each.base.z) < each.r * 6.0f)
            {
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, each.base - glm::vec3(0.0f, each.r, 0.0f), glm::mix(each.base, each.tip, 0.24f), each.r * 1.7f, each.r * 0.95f), each.r * 0.9f);
            }
        }
        switch (m_form)
        {
        case Form::Serpent:
        case Form::Armoured:
        case Form::Barbed:
            break;
        case Form::Eel:
            // A fin the length of its back and under its tail, a ribbon
            if (t > 0.12f)
            {
                const float rise = body(t) * squash.y;
                d = Sdf::SmoothUnion(d, 0.55f * Sdf::Ellipsoid(glm::vec3(p.x, p.y - rise * 0.9f, p.z - 0.56f * L), glm::vec3(thin(0.05f * R, L) * 1.3f, 0.45f * R, 0.46f * L)), R * 0.1f);
                if (t > 0.45f)
                {
                    d = Sdf::SmoothUnion(d, 0.55f * Sdf::Ellipsoid(glm::vec3(p.x, p.y + rise * 0.9f, p.z - 0.75f * L), glm::vec3(thin(0.05f * R, L) * 1.3f, 0.35f * R, 0.28f * L)), R * 0.1f);
                }
            }
            break;
        case Form::Gulper:
            // A low fin down the back of its whip
            if (t > 0.3f)
            {
                d = Sdf::SmoothUnion(d, 0.55f * Sdf::Ellipsoid(glm::vec3(p.x, p.y - body(t) * 0.8f, p.z - 0.68f * L), glm::vec3(thin(0.04f * R, L) * 1.3f, 0.3f * R, 0.34f * L)), R * 0.08f);
            }
            break;
        case Form::Ribbon:
            // Its crest from the back of its head to its tail, its edge ragged
            if (p.z > head * 0.85f)
            {
                const float ragged = 1.0f + 0.16f * std::sin(p.z * kTau / (L * 0.035f)) * std::sin(p.z * kTau / (L * 0.021f));
                const float tall = R * 1.05f * ragged * glm::smoothstep(head * 0.85f / L, head * 1.7f / L, t);
                d = Sdf::SmoothUnion(d, 0.5f * Sdf::Ellipsoid(glm::vec3(p.x, p.y - body(t) * squash.y * 0.85f, p.z - 0.55f * L), glm::vec3(thin(0.045f * R, L) * 1.3f, std::max(tall, 0.1f * R), 0.47f * L)), R * 0.08f);
            }
            break;
        case Form::Broad:
            // The skirt, standing in ripples down each side
            if (p.z > head * 1.1f)
            {
                const float out = R * 1.5f * glm::smoothstep(head * 1.1f / L, head * 2.4f / L, t) * (1.0f - glm::smoothstep(0.75f, 1.0f, t));
                if (out > 0.05f * R)
                {
                    const float edge = glm::smoothstep(0.5f * R, body(t) * squash.x + out, std::abs(p.x));
                    const float lift = edge * 0.34f * R * std::sin(p.z * kTau / (L * 0.055f) + (p.x > 0.0f ? 0.0f : 1.3f));
                    const float sheet = std::max(std::abs(p.y - lift) - thin(0.05f * R, L), std::abs(p.x) - body(t) * squash.x - out);
                    d = Sdf::SmoothUnion(d, 0.5f * sheet, R * 0.12f);
                }
            }
            break;
        case Form::Dragon:
        {
            for (const float side : {-1.0f, 1.0f})
            {
                const float r0 = body(0.17f);
                const glm::vec3 root{side * r0 * 0.75f, -r0 * 0.2f, 0.17f * L};
                const glm::vec3 flat{p.x, root.y + (p.y - root.y) * 3.0f, p.z};
                d = Sdf::SmoothUnion(d, 0.33f * Sdf::RoundCone(flat, root, root + glm::vec3(side * R * 1.3f, -R * 0.3f, 0.07f * L), 0.35f * R, 0.06f * R), R * 0.15f);
            }
            break;
        }
        case Form::Starved:
        {
            // Ribs, a backbone, and its belly drawn up under them
            const float r = body(t);
            const float on = glm::smoothstep(0.15f, 0.2f, t) * (1.0f - glm::smoothstep(0.62f, 0.8f, t));
            const float side = glm::smoothstep(0.25f, 0.65f, std::abs(p.x) / r) * (1.0f - glm::smoothstep(0.45f, 0.85f, p.y / r));
            d -= on * side * std::cos((t * 30.0f - 0.3f * p.y / r) * kTau) * r * 0.08f;
            d += on * glm::smoothstep(-0.35f, -0.95f, p.y / r) * r * 0.22f;
            const float each = 0.03f;
            const float at = std::max(std::round(t / each) * each, head * 1.3f / L);
            if (at < 0.96f)
            {
                const float size = body(at);
                d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::vec3(0.0f, size * 0.85f, at * L), glm::vec3(0.0f, size * 1.25f, (at + 0.008f) * L), thin(0.22f * size, L), thin(0.1f * size, L)), size * 0.16f);
            }
            break;
        }
        case Form::Count:
            break;
        }
        return d + (Sdf::Fbm(p / (R * 0.7f), grain, 2) - 0.5f) * R * bumps;
    };
    const float reachX = R * (m_form == Form::Broad ? 3.4f : m_form == Form::Gulper ? 2.4f : m_form == Form::Dragon ? 2.3f : 1.8f);
    const float reachY = R * (m_form == Form::Barbed ? 2.4f : m_form == Form::Ribbon ? 2.2f : m_form == Form::Gulper || m_form == Form::Broad ? 2.8f : m_form == Form::Dragon ? 2.4f : 1.8f) *
                         squash.y;
    // Its lower jaw, apart from the rest
    m_jawHinge = glm::vec3(0.0f, mouthY, mouthBack);
    // How much of a point of its head goes with the jaw as it opens
    const auto jawWeight = [&](const glm::vec3& p)
    {
        if (p.y > mouthY)
        {
            return 0.0f;
        }
        const float back = 1.0f - glm::smoothstep(mouthBack - 0.1f * head, mouthBack + 0.5f * head, p.z);
        const float behindCorner = glm::smoothstep(mouthBack - 0.3f * head, mouthBack + 0.02f * head, p.z);
        const float low = glm::mix(1.0f, 1.0f - glm::smoothstep(mouthY - 0.45f * R, mouthY, p.y), behindCorner);
        return std::clamp(back * low, 0.0f, 1.0f);
    };
    std::vector<float> jawWeights;
    // Built in three
    MeshData mesh;
    m_weights.clear();
    const auto part = [&](const std::function<float(const glm::vec3&)>& shape, const glm::vec3& lo, const glm::vec3& hi, float step, size_t budget, bool jaw)
    {
        const auto normalAt = [&](const glm::vec3& p)
        {
            const float h = step * 0.5f;
            const glm::vec3 n{shape(p + glm::vec3(h, 0, 0)) - shape(p - glm::vec3(h, 0, 0)), shape(p + glm::vec3(0, h, 0)) - shape(p - glm::vec3(0, h, 0)),
                              shape(p + glm::vec3(0, 0, h)) - shape(p - glm::vec3(0, 0, h))};
            const float length = glm::length(n);
            return length > 1e-6f ? n / length : glm::vec3(0.0f, 1.0f, 0.0f);
        };
        const MeshData piece = Sculpted(
            [&]
            {
                const DistanceGrid grid = SampleDistance(lo, hi, step, shape);
                MeshData made = LargestPiece(SurfaceNets(grid));
                if (made.indices.size() / 3 > budget)
                {
                    std::vector<uint32_t> kept;
                    made = LargestPiece(SimplifyMesh(made, budget, step * 0.05f, kept));
                }
                for (MeshVertex& vertex : made.vertices)
                {
                    vertex.position -= normalAt(vertex.position) * shape(vertex.position);
                    vertex.normal = normalAt(vertex.position);
                }
                return made;
            });
        const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        for (MeshVertex vertex : piece.vertices)
        {
            const glm::vec3 p = vertex.position;
            const float t = std::clamp(p.z / L, 0.0f, 1.0f);
            const float back = glm::smoothstep(-0.4f, 0.5f, vertex.normal.y);
            glm::vec3 colour = glm::mix(m_look.underside, m_look.skin, back);
            colour = glm::mix(colour, m_look.markings, SkinMarkingAt(m_look, p, vertex.normal, R * 0.6f));
            const float inGroove = 1.0f - glm::smoothstep(0.0f, groove * 0.6f, (ringed(t) / std::max(body(t), 1.0e-3f)) - (1.0f - groove));
            colour *= 1.0f - 0.35f * inGroove * (t > head / L ? 1.0f : 0.0f);
            float covered = 1.0f;
            if (p.z < head * 1.2f)
            {
                // The lips' edges, along the mouth line, a dark wet red
                colour = glm::mix(colour, glm::vec3(0.2f, 0.04f, 0.06f), 1.0f - glm::smoothstep(0.0f, fine * 2.0f, std::max(inMouth(p), 0.0f)));
                // Its gums and the inside of its mouth a wet dark pink, darker further in
                const float inside = 1.0f - glm::smoothstep(0.0f, fine * 2.5f, std::min(std::abs(palate(p)), std::abs(trough(p))));
                const float deep = glm::smoothstep(mouthFront, mouthBack + 0.2f * head, p.z);
                covered = 1.0f - inside;
                colour = glm::mix(colour, glm::mix(glm::vec3(0.55f, 0.16f, 0.18f), glm::vec3(0.18f, 0.03f, 0.05f), deep), inside);
                colour = glm::mix(colour, glm::vec3(0.04f, 0.01f, 0.015f), 1.0f - glm::smoothstep(0.0f, fine * 3.0f, std::abs(throat(p))));

            }
            vertex.color = SkinColour(colour, 0.9f);
            vertex.uv = {covered, 0.0f};
            mesh.vertices.push_back(vertex);
            m_weights.push_back(SkinWeights{});
            jawWeights.push_back(jaw ? jawWeight(p) : 0.0f);
        }
        for (const uint32_t index : piece.indices)
        {
            mesh.indices.push_back(first + index);
        }
    };
    const float front = -1.1f * head * snout - 0.15f * head;
    const float neckEnd = head * (m_form == Form::Dragon ? 2.2f : 1.5f);
    part([&](const glm::vec3& p) { return std::max(field(p), neckEnd - head * 0.3f - p.z); }, {-reachX, -reachY, neckEnd - head * 0.4f}, {reachX, reachY, std::max(1.04f * L, L + body(1.0f) * 1.2f + cell * 2.0f)}, cell, 13000,
         false);
    const glm::vec3 headLo{-std::min(reachX, std::max(skullW * 1.6f, R * 1.4f)), -reachY, front};
    const glm::vec3 headHi{-headLo.x, reachY, neckEnd};
    const auto inset = [&](float z) { return cell * 0.35f * glm::smoothstep(neckEnd - head * 0.45f, neckEnd, z); };
    part([&](const glm::vec3& p)
         {
             // The roof of its mouth cut only up into the skull
             const float solid = std::max(field(p) + inset(p.z), p.z - neckEnd + fine);
             const float hollow = std::min(std::max(palate(p), mouthY - p.y), std::max(trough(p), p.y - mouthY));
             return Sdf::SmoothCut(Sdf::SmoothCut(solid, hollow, 0.04f * R), throat(p), 0.05f * R);
         },
         headLo, headHi, fine, 22000, true);
    // Its teeth and fangs
    {
        const auto cone = [&](const glm::vec3& base, const glm::vec3& tip, float radius, const glm::vec3& foot = {0.62f, 0.56f, 0.46f}, const glm::vec3& end = {0.9f, 0.87f, 0.78f})
        {
            constexpr int kSides = 10;
            const glm::vec3 axis = glm::normalize(tip - base + glm::vec3(1e-5f));
            const glm::vec3 side = glm::normalize(glm::cross(axis, std::abs(axis.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
            const glm::vec3 other = glm::cross(axis, side);
            // Rooted no deeper than the flesh it stands in
            float depth = radius * 0.6f;
            while (depth > 0.0f && field(base - axis * depth) > -radius * 0.3f)
            {
                depth -= radius * 0.1f;
            }
            const glm::vec3 root = base - axis * std::max(depth, 0.0f);
            const bool lower = base.y < mouthY;
            const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
            const float length = glm::distance(root, tip);
            for (int k = 0; k <= kSides; ++k)
            {
                const float a = kTau * static_cast<float>(k % kSides) / kSides;
                const glm::vec3 out = side * std::cos(a) + other * std::sin(a);
                MeshVertex ring;
                float reach = radius;
                while (reach > radius * 0.35f && field(root + out * reach) > -0.002f * R && field(root) < 0.0f)
                {
                    reach -= radius * 0.1f;
                }
                ring.position = root + out * reach;
                ring.normal = glm::normalize(out * length + axis * radius);
                ring.color = SkinColour(foot, 0.9f);
                mesh.vertices.push_back(ring);
                MeshVertex point;
                point.position = tip;
                point.normal = ring.normal;
                point.color = SkinColour(end, 0.9f);
                mesh.vertices.push_back(point);
            }
            for (int k = 0; k < kSides; ++k)
            {
                const uint32_t a0 = first + static_cast<uint32_t>(k * 2);
                mesh.indices.insert(mesh.indices.end(), {a0, a0 + 2, a0 + 1, a0 + 1, a0 + 2, a0 + 3});
            }
            m_weights.resize(mesh.vertices.size(), SkinWeights{});
            // A lower tooth with its jaw as much as the gum it stands in
            jawWeights.resize(mesh.vertices.size(), lower ? std::max(jawWeight(base), 0.0f) : 0.0f);
        };
        for (const auto& [base, tip] : teeth)
        {
            cone(base, tip, toothR);
        }
        for (const Fang& fang : fangs)
        {
            cone(fang.base, fang.tip, fang.r);
        }
        for (const Fang& each : horn)
        {
            cone(each.base, each.tip, each.r, glm::mix(m_look.skin * 0.5f, glm::vec3(0.16f, 0.12f, 0.09f), 0.6f), {0.42f, 0.36f, 0.28f});
        }
    }

    // Its bones: the spine, head first
    m_restInverse.assign(static_cast<size_t>(N), glm::mat4(1.0f));
    for (int k = 0; k < N; ++k)
    {
        m_restInverse[static_cast<size_t>(k)] = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -L * static_cast<float>(k) / static_cast<float>(N - 1)));
    }
    const auto weigh = [&](const glm::vec3& p)
    {
        SkinWeights weights;
        // The head all on the first bone
        const float s = std::clamp(p.z / L, 0.0f, 1.0f) * static_cast<float>(N - 1);
        const int b0 = std::min(static_cast<int>(s), N - 2);
        const float f = std::clamp(s - static_cast<float>(b0), 0.0f, 1.0f);
        const float link = L / static_cast<float>(N - 1);
        const float u = glm::smoothstep(head, head + link, p.z);
        weights.bone[0] = 0;
        weights.weight[0] = 1.0f - u;
        weights.bone[1] = static_cast<uint8_t>(b0);
        weights.weight[1] = u * (1.0f - f);
        weights.bone[2] = static_cast<uint8_t>(b0 + 1);
        weights.weight[2] = u * f;
        return weights;
    };
    for (size_t i = 0; i < mesh.vertices.size(); ++i)
    {
        // Each on the spine
        m_weights[i] = weigh(mesh.vertices[i].position);
        const float jaw = i < jawWeights.size() ? jawWeights[i] : 0.0f;
        if (jaw > 0.0f)
        {
            for (int k = 0; k < 3; ++k)
            {
                m_weights[i].weight[static_cast<size_t>(k)] *= 1.0f - jaw;
            }
            m_weights[i].bone[3] = static_cast<uint8_t>(N);
            m_weights[i].weight[3] = jaw;
        }
    }
    m_rest = mesh;

    // Its eyes, high on its skull under the brow
    std::vector<glm::vec4> eyes;
    const int pairs = 2;
    const float eyeR = R * random.Range(0.065f, 0.08f);
    for (int k = 0; k < pairs; ++k)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            // In the socket under its brow
            const float r = k == 0 ? eyeR : eyeR * 0.8f;
            glm::vec3 out;
            const glm::vec3 on = eyeOn(k, side, out);
            eyes.push_back(glm::vec4(on - out * (r * 0.35f) - glm::vec3(0.0f, 0.0f, r * 0.2f), r));
        }
    }
    MakeBeads(eyes, 0.75f);
    m_eyeWeights.clear();
    for (const MeshVertex& vertex : m_eyeRest.vertices)
    {
        m_eyeWeights.push_back(weigh(vertex.position));
    }
    const bool eyesGlow = m_look.photophores > 0 || random.Unit() < 0.4f;
    // Its lights, on some
    m_glowRest = MeshData{};
    m_glowWeights.clear();
    if (m_look.photophores > 0)
    {
        std::vector<glm::vec4> lights;
        const int count = 10 + static_cast<int>(random.Unit() * 14.0f);
        for (int i = 0; i < count; ++i)
        {
            const float t = 0.12f + 0.73f * static_cast<float>(i) / static_cast<float>(count - 1);
            for (const float side : {-1.0f, 1.0f})
            {
                const glm::vec3 inside{0.0f, body(t) * 0.1f, t * L};
                const glm::vec3 on = OnSkin(field, inside, glm::vec3(side, -0.15f, 0.0f), R * 3.0f);
                if (std::abs(field(on)) < std::max(body(t) * 0.15f, 0.3f))
                {
                    lights.push_back(glm::vec4(on, std::max(body(t) * 0.06f, 0.15f)));
                }
            }
        }
        m_glowRest = Beads(lights);
        for (const MeshVertex& vertex : m_glowRest.vertices)
        {
            m_glowWeights.push_back(weigh(vertex.position));
        }
    }
    if (t_into != nullptr)
    {
        return;
    }
    MakeVisual(meshes, m_rest, m_glowRest.indices.empty() ? nullptr : &m_glowRest, &m_eyeRest, eyesGlow, true);
    m_skinning.assign(static_cast<size_t>(N + 1), glm::mat4(1.0f)); // Its spine's, and its jaw's
    m_jawBone = N;
    FindJawTip();
    // What rounds find
    for (int k = 0; k + 1 < N; ++k)
    {
        BoneBox box;
        box.bone = k;
        box.halfLength = L / static_cast<float>(N - 1) * 0.5f;
        box.head = k == 0;
        box.body = m_physics.CreateCapsule(box.halfLength, std::max(m_radius[static_cast<size_t>(k)], 0.5f), Transform{}, BodyMotion::Kinematic, 1000.0f,
                                           PhysicsLayer::Hitbox);
        box.solid = m_physics.CreateCapsule(box.halfLength, std::max(m_radius[static_cast<size_t>(k)] * 0.85f, 0.4f), Transform{}, BodyMotion::Kinematic, 1000.0f,
                                            PhysicsLayer::Moving);
        if (box.body.IsValid())
        {
            m_boxes.push_back(box);
        }
    }
    // Laid out straight behind where it starts
    const glm::vec3 behind = Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, 1.0f);
    for (int i = 0; i < 64; ++i)
    {
        m_trail.push_back(m_position + behind * (L * 1.3f * static_cast<float>(i) / 63.0f));
    }
}

void Giant::AnimateSwimmer(const GiantWorld& world, float time, float dt)
{
    const int N = m_spineBones;
    const float L = m_size;
    // Where its front has been
    if (m_trail.empty())
    {
        const glm::vec3 behind = Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, 1.0f);
        for (int i = 0; i <= 300; ++i)
        {
            m_trail.push_back(m_position + behind * (L / 200.0f * static_cast<float>(i)));
        }
    }
    if (glm::distance(m_trail.front(), m_position) > L / 200.0f)
    {
        m_trail.push_front(m_position);
        while (m_trail.size() > 400)
        {
            m_trail.pop_back();
        }
    }
    const auto alongTrail = [&](float distance)
    {
        float walked = 0.0f;
        glm::vec3 last = m_position;
        for (const glm::vec3& point : m_trail)
        {
            const float step = glm::distance(last, point);
            if (walked + step >= distance && step > 1e-5f)
            {
                return glm::mix(last, point, (distance - walked) / step);
            }
            walked += step;
            last = point;
        }
        // Past the end of where it has been
        glm::vec3 back = m_trail.size() >= 2 ? m_trail.back() - m_trail[m_trail.size() - 2] : glm::vec3(0.0f);
        back.y = 0.0f;
        back = glm::length(back) > 1e-3f ? glm::normalize(back) : Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, 1.0f);
        return last + back * (distance - walked);
    };
    const bool dead = m_mode == Mode::Dead;
    const float speed = glm::length(m_velocity);
    // Up through the top of the water at somebody, or to breathe, and down again
    {
        const float wanted = m_surfaceUntil > 0.0f || m_mode == Mode::Strike ? 1.0f : 0.0f;
        m_breach += std::clamp(wanted - m_breach, -dt * 0.45f, dt * 0.9f);
    }
    if (!dead)
    {
        // Its beat as quick as it is going
        m_swimPhase += dt * (0.12f + speed / std::max(L * 0.35f, 1.0f));
    }
    // Down in the silt, and up out of it in a cloud
    if (Lying())
    {
        m_lieEase = std::min(m_lieEase + dt / 7.0f, 1.0f);
    }
    else
    {
        if (m_wasLying && m_lieEase > 0.3f && !dead)
        {
            m_silt = m_spineAt;
        }
        m_lieEase = std::max(m_lieEase - dt * 1.2f, 0.0f);
    }
    m_wasLying = Lying();
    // Its lights out as it comes at somebody, and all of them up as it goes for them
    if (MeshRenderer* renderer = m_glowEntity.IsValid() ? m_scene.GetMeshRenderer(m_glowEntity) : nullptr)
    {
        const float breath = 0.5f + 0.5f * std::sin(time * 0.7f + static_cast<float>(m_seed % 13u));
        const float wanted = dead || Lying() ? 0.0f
                             : m_mode == Mode::Strike ? 1.7f
                             : m_mode == Mode::Hunt ? 0.02f
                             : m_mode == Mode::Notice ? (std::sin(time * 9.0f) > 0.0f ? 1.2f : 0.25f)
                             : m_mode == Mode::Approach ? 0.45f
                                                        : 0.55f + 0.45f * breath;
        m_glowNow += (wanted - m_glowNow) * std::min(dt * (m_mode == Mode::Strike || m_mode == Mode::Notice ? 9.0f : 1.6f), 1.0f);
        renderer->material.emissive = m_glowFull * m_glowNow;
    }
    // Dead, a ragdoll
    std::vector<glm::mat4> frames(static_cast<size_t>(N));
    if (dead)
    {
        PoseDeadSwimmer(world, dt, frames);
    }
    else
    {
        std::vector<glm::vec3> spine(static_cast<size_t>(N));
        const float link = L / static_cast<float>(N - 1);
        {
            for (int k = 0; k < N; ++k)
            {
                // Taken over a stretch of the way it went, so a corner in that is rounded as each joint comes to it
                const float at = link * static_cast<float>(k);
                const float either = std::min(at, link);
                glm::vec3 sum = alongTrail(at) * 4.0f;
                for (int n = 1; n < 4; ++n)
                {
                    const float off = either * static_cast<float>(n) * 0.25f;
                    sum += (alongTrail(at - off) + alongTrail(at + off)) * static_cast<float>(4 - n);
                }
                spine[static_cast<size_t>(k)] = sum / 16.0f;
                // Kept in the water, all of it, unless it means to come up
                glm::vec3& p = spine[static_cast<size_t>(k)];
                const float r = k < static_cast<int>(m_radius.size()) ? m_radius[static_cast<size_t>(k)] : 1.0f;
                if (world.ground)
                {
                    const float floor = world.ground(p.x, p.z);
                    float surface = 0.0f;
                    if (m_breach < 0.99f && world.water && world.water(glm::vec3(p.x, floor + 0.5f, p.z), surface) > 0.0f)
                    {
                        // With its spines and fins under too, but where its front comes up at somebody
                        const float front = 1.0f - glm::smoothstep(0.12f, 0.45f, static_cast<float>(k) / static_cast<float>(N - 1));
                        p.y = std::min(p.y, surface - r * glm::mix(1.6f, 0.2f, m_breach * front));
                    }
                    p.y = std::max(p.y, floor + r * 0.6f);
                    p.y = glm::mix(p.y, floor + r * 0.12f, glm::smoothstep(0.0f, 1.0f, m_lieEase));
                }
                // Out of whatever is built down there, the same side as the rest of it
                if (world.outOf)
                {
                    p = world.outOf(p, r + 0.6f, k > 0 ? spine[static_cast<size_t>(k - 1)] : p);
                }
            }
        }
        // Its body a smooth curve along the way its front went
        {
            for (int pass = 0; pass < 3; ++pass)
            {
                std::vector<glm::vec3> smoothed = spine;
                for (int k = 1; k + 1 < N; ++k)
                {
                    smoothed[static_cast<size_t>(k)] =
                        glm::mix(spine[static_cast<size_t>(k)], (spine[static_cast<size_t>(k - 1)] + spine[static_cast<size_t>(k + 1)]) * 0.5f, 0.5f);
                }
                spine = std::move(smoothed);
            }
            // Eased from where each joint was a moment ago
            if (m_spineEased.size() != spine.size())
            {
                m_spineEased = spine;
            }
            for (int k = 1; k < N; ++k)
            {
                const float u = static_cast<float>(k) / static_cast<float>(N - 1);
                glm::vec3& p = m_spineEased[static_cast<size_t>(k)];
                p += (spine[static_cast<size_t>(k)] - p) * std::min(dt * glm::mix(14.0f, 6.0f, u), 1.0f);
                const glm::vec3& prior = m_spineEased[static_cast<size_t>(k - 1)];
                const glm::vec3 along = p - prior;
                const float have = glm::length(along);
                const float want = glm::distance(spine[static_cast<size_t>(k)], spine[static_cast<size_t>(k - 1)]);
                if (have > 1e-4f)
                {
                    p = prior + along * (want / have);
                }
            }
            m_spineEased[0] = spine[0];
            spine = m_spineEased;
        }
        // Its swimming: a wave down it, growing to the tail
        const float effort = std::clamp(speed / std::max(m_speed, 0.5f), 0.2f, 1.0f) * (1.0f - 0.97f * m_lieEase);
        const float amplitude = m_form == Form::Eel || m_form == Form::Gulper ? 0.05f : m_form == Form::Ribbon ? 0.06f : m_form == Form::Armoured || m_form == Form::Broad ? 0.028f : 0.04f;
        // Its tail drawn aside, and swept through
        float sweep = 0.0f;
        if (m_signal == kTail)
        {
            const float at = time - m_signalSince;
            const float through = glm::smoothstep(0.5f, 0.95f, at);
            sweep = -0.5f * glm::smoothstep(0.0f, 0.5f, at) * (1.0f - through) + through * (1.0f - glm::smoothstep(1.05f, 2.0f, at));
        }
        {
            std::vector<glm::vec3> waved = spine;
            for (int k = 0; k < N; ++k)
            {
                const float t = static_cast<float>(k) / static_cast<float>(N - 1);
                const glm::vec3 along = spine[static_cast<size_t>(std::min(k + 1, N - 1))] - spine[static_cast<size_t>(std::max(k - 1, 0))];
                glm::vec3 right = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), along);
                right = glm::length(right) > 1e-4f ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
                waved[static_cast<size_t>(k)] += right * (amplitude * L * std::pow(t, 0.8f) * std::sin(m_swimPhase * kTau - t * 6.0f) * effort + 0.17f * L * std::pow(t, 2.2f) * sweep);
                if (world.outOf && k > 0)
                {
                    waved[static_cast<size_t>(k)] = world.outOf(waved[static_cast<size_t>(k)], (k < static_cast<int>(m_radius.size()) ? m_radius[static_cast<size_t>(k)] : 1.0f) + 0.4f, spine[static_cast<size_t>(k)]);
                }
            }
            spine = std::move(waved);
        }
        // Its skull does not bend: it comes round to where the neck meets it, and the rest follows on from its back,
        // every joint as far from the last as it was made and none bent sharper than a neck bends
        std::vector<glm::vec3> ways(static_cast<size_t>(N));
        {
            const float reach = m_headLength + link * 1.5f;
            const float s = std::min(reach / link, static_cast<float>(N - 2));
            const int k0 = static_cast<int>(s);
            glm::vec3 way = glm::mix(spine[static_cast<size_t>(k0)], spine[static_cast<size_t>(k0 + 1)], s - static_cast<float>(k0)) - spine[0];
            way = glm::length(way) > 1e-4f ? glm::normalize(way) : Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, 1.0f);
            m_skullBack = glm::length(m_skullBack) < 0.5f ? way : glm::normalize(m_skullBack + (way - m_skullBack) * std::min(dt * 9.0f, 1.0f) + glm::vec3(1e-6f));
            constexpr float kMostBend = 0.30f;
            ways[0] = m_skullBack;
            glm::vec3 meant = spine[0];
            for (int k = 1; k < N; ++k)
            {
                const glm::vec3& last = ways[static_cast<size_t>(k - 1)];
                glm::vec3 next = last;
                if (link * static_cast<float>(k - 1) >= m_headLength)
                {
                    const glm::vec3 to = spine[static_cast<size_t>(k)] - meant;
                    next = glm::length(to) > 1e-4f ? glm::normalize(to) : last;
                    const float bend = std::acos(std::clamp(glm::dot(last, next), -1.0f, 1.0f));
                    // Stiffer the nearer it comes to as far as it goes
                    const float over = bend / (link * static_cast<float>(k - 2) < m_headLength ? kMostBend * 0.72f : kMostBend); // And stiffest where its head sits
                    next = glm::normalize(glm::mix(last, next, 1.0f / std::sqrt(std::sqrt(1.0f + over * over * over * over))) + glm::vec3(1e-6f));
                }
                ways[static_cast<size_t>(k)] = next;
                meant = spine[static_cast<size_t>(k)];
                spine[static_cast<size_t>(k)] = spine[static_cast<size_t>(k - 1)] + next * link;
            }
        }
        for (int k = 0; k < N; ++k)
        {
            const glm::vec3 back = ways[static_cast<size_t>(k)] + ways[static_cast<size_t>(std::min(k + 1, N - 1))];
            frames[static_cast<size_t>(k)] = Frame(spine[static_cast<size_t>(k)], glm::normalize(back + glm::vec3(1e-6f)));
        }
        for (int k = 0; k < N; ++k)
        {
            m_skinning[static_cast<size_t>(k)] = frames[static_cast<size_t>(k)] * m_restInverse[static_cast<size_t>(k)];
        }
    }
    // Its jaw: nearly shut going about, breathing water through it
    {
        float wanted = 0.12f + 0.05f * std::sin(time * 0.6f + static_cast<float>(m_seed % 11u));
        if (dead)
        {
            wanted = 0.45f;
        }
        else if (m_mode == Mode::Strike)
        {
            const bool bit = m_shownOnly ? m_strike > 0.75f : m_struck;
            wanted = bit ? 0.0f : m_strike < 0.2f ? 0.3f : 1.0f;
        }
        else if (m_mode == Mode::Hunt)
        {
            wanted = 0.38f + 0.14f * std::sin(time * 1.4f + static_cast<float>(m_seed % 7u));
        }
        else if (m_mode == Mode::Notice || m_mode == Mode::Approach)
        {
            wanted = 0.25f;
        }
        if (Lying())
        {
            wanted = 0.0f;
        }
        if (m_gapeHeld >= 0.0f)
        {
            wanted = m_gapeHeld;
        }
        m_gape += (wanted - m_gape) * std::min(dt * (wanted < m_gape ? 10.0f : 3.0f), 1.0f);
        m_gape = dead ? GapeClear(world, m_skinning[0], m_gape, 0.62f) : m_gape;
        const glm::mat4 jaw = glm::translate(glm::mat4(1.0f), m_jawHinge) * glm::rotate(glm::mat4(1.0f), -m_gape * 0.62f, glm::vec3(1.0f, 0.0f, 0.0f)) *
                              glm::translate(glm::mat4(1.0f), -m_jawHinge);
        if (m_skinning.size() > static_cast<size_t>(N))
        {
            m_skinning[static_cast<size_t>(N)] = m_skinning[0] * jaw;
        }
    }
    m_spineAt.resize(static_cast<size_t>(N));
    for (int k = 0; k < N; ++k)
    {
        m_spineAt[static_cast<size_t>(k)] = glm::vec3(frames[static_cast<size_t>(k)][3]);
    }
    const glm::vec3 origin = m_position;
    const auto recentre = [&](std::vector<MeshVertex>& vertices, AABB& box)
    {
        for (MeshVertex& vertex : vertices)
        {
            vertex.position -= origin;
        }
        box.min -= origin;
        box.max -= origin;
    };
    const auto place = [&](Entity entity)
    {
        if (Transform* transform = entity.IsValid() ? m_scene.GetTransform(entity) : nullptr)
        {
            transform->position = origin;
            transform->rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }
    };
    AABB bounds;
    SkinMesh(m_rest, m_weights, m_skinning, m_skinned, bounds);
    recentre(m_skinned, bounds);
    m_meshes.UpdateDynamic(m_skinMesh, m_skinned, bounds);
    place(m_skinEntity);
    if (m_glowEntity.IsValid())
    {
        AABB glowBounds;
        SkinMesh(m_glowRest, m_glowWeights, m_skinning, m_glowSkinned, glowBounds);
        recentre(m_glowSkinned, glowBounds);
        m_meshes.UpdateDynamic(m_glowMesh, m_glowSkinned, glowBounds);
        place(m_glowEntity);
    }
    if (m_eyeEntity.IsValid())
    {
        AABB eyeBounds;
        TurnEyes(time, dt);
        SkinMesh(m_eyeRest, m_eyeWeights, m_skinning, m_eyeSkinned, eyeBounds);
        recentre(m_eyeSkinned, eyeBounds);
        m_meshes.UpdateDynamic(m_eyeMesh, m_eyeSkinned, eyeBounds);
        place(m_eyeEntity);
        AABB lidBounds;
        SkinMesh(m_lidRest, m_lidWeights, m_skinning, m_lidSkinned, lidBounds);
        recentre(m_lidSkinned, lidBounds);
        m_meshes.UpdateDynamic(m_lidMesh, m_lidSkinned, lidBounds);
        place(m_lidEntity);
    }
    if (!dead)
    {
        KeepLiving(dt);
    }
    // Its head and its jaws, just under and ahead of it
    const glm::mat4& headFrame = frames[0];
    m_head = glm::vec3(headFrame[3]) + glm::vec3(headFrame[1]) * (m_radius[0] * 0.2f);
    m_holdWanted = glm::vec3(headFrame[3]) - glm::vec3(headFrame[1]) * (m_radius[0] * 0.15f) - glm::vec3(headFrame[2]) * (m_radius[0] * 0.3f);
    m_holdPoint = m_holdWanted;
    // What rounds find, down its spine
    for (const BoneBox& box : m_boxes)
    {
        const glm::vec3 a = glm::vec3(frames[static_cast<size_t>(box.bone)][3]);
        const glm::vec3 b = glm::vec3(frames[static_cast<size_t>(box.bone + 1)][3]);
        Transform transform;
        transform.position = (a + b) * 0.5f;
        const glm::vec3 along = b - a;
        transform.rotation = glm::length(along) > 1e-4f ? glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(along)) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        m_physics.SetTransform(box.body, transform);
        if (box.solid.IsValid())
        {
            m_physics.SetTransform(box.solid, transform);
        }
    }
}

// Dead: a ragdoll

void Giant::KeepLiving(float dt)
{
    if (dt > 0.0f)
    {
        std::swap(m_livingBefore, m_livingNow);
        m_livingNow = m_skinning;
        m_livingSeconds = dt;
    }
}

std::vector<std::vector<glm::vec3>> Giant::FleshOf(const std::vector<int>& pieceOf, size_t pieces) const
{
    std::vector<std::vector<glm::vec3>> flesh(pieces);
    std::vector<MeshVertex> posed;
    AABB bounds;
    SkinMesh(m_rest, m_weights, m_skinning, posed, bounds);
    for (size_t v = 0; v < posed.size() && v < m_weights.size(); ++v)
    {
        size_t most = 0;
        for (size_t k = 1; k < 4; ++k)
        {
            most = m_weights[v].weight[k] > m_weights[v].weight[most] ? k : most;
        }
        const size_t bone = m_weights[v].bone[most];
        if (bone < pieceOf.size() && pieceOf[bone] >= 0)
        {
            flesh[static_cast<size_t>(pieceOf[bone])].push_back(posed[v].position);
        }
    }
    return flesh;
}

void Giant::FindJawTip()
{
    float most = 0.0f;
    for (size_t v = 0; v < m_rest.vertices.size() && v < m_weights.size() && m_jawBone > 0; ++v)
    {
        const float far = glm::distance(m_rest.vertices[v].position, m_jawHinge);
        if (m_weights[v].bone[0] == m_jawBone && m_weights[v].weight[0] > 0.9f && far > most)
        {
            most = far;
            m_jawTip = m_rest.vertices[v].position;
        }
    }
}

float Giant::GapeClear(const GiantWorld& world, const glm::mat4& skull, float gape, float turn) const
{
    const auto under = [&](float open)
    {
        const glm::vec3 local = m_jawHinge + glm::angleAxis(-open * turn, glm::vec3(1.0f, 0.0f, 0.0f)) * (m_jawTip - m_jawHinge);
        const glm::vec3 tip = glm::vec3(skull * glm::vec4(local, 1.0f));
        const glm::vec3 half = glm::vec3(skull * glm::vec4((local + m_jawHinge) * 0.5f, 1.0f));
        return tip.y < world.ground(tip.x, tip.z) || half.y < world.ground(half.x, half.z);
    };
    while (world.ground && gape > 0.02f && under(gape))
    {
        gape -= 0.02f;
    }
    return std::max(gape, 0.0f);
}

glm::vec3 Giant::FallsToward() const
{
    const glm::vec3 going{m_velocity.x, 0.0f, m_velocity.z};
    if (glm::length(going) > 1.5f)
    {
        return glm::normalize(going);
    }
    uint32_t roll = (m_seed ^ (m_seed >> 15)) * 0x2C1B3C6Du;
    roll = (roll ^ (roll >> 12)) * 0x297A2D39u;
    roll ^= roll >> 15;
    constexpr float kWays[] = {0.0f, 1.0f, -1.0f, 2.0f};
    const float turned = glm::half_pi<float>() * (kWays[roll % 4u] + (static_cast<float>((roll >> 2) % 100u) * 0.01f - 0.5f) * 0.6f);
    const glm::vec3 ahead = -glm::vec3(m_skinning[0][2]);
    return glm::angleAxis(turned, glm::vec3(0.0f, 1.0f, 0.0f)) * Unit(glm::vec3(ahead.x, 0.0f, ahead.z), glm::vec3(0.0f, 0.0f, -1.0f));
}

void Giant::PoseDeadWalker(const GiantWorld& world, float dt)
{
    const bool jawed = m_jawBone > 1 && m_jawBone < static_cast<int>(m_skinning.size());
    if (!m_limp.Active())
    {
        // From just as it was drawn alive
        if (m_livingNow.size() == m_skinning.size())
        {
            m_skinning = m_livingNow;
        }
        const size_t legs = m_legs.size();
        const auto legPiece = [](size_t leg, int part) { return static_cast<int>(2 + 3 * leg) + part; };
        const size_t count = 2 + 3 * legs + m_arms.size();
        std::vector<int> pieceOf(m_skinning.size(), -1);
        const auto give = [&](int bone, int piece)
        {
            if (bone >= 0 && static_cast<size_t>(bone) < pieceOf.size())
            {
                pieceOf[static_cast<size_t>(bone)] = piece;
            }
        };
        give(0, 0);
        give(1, 1);
        for (size_t k = 0; k < legs; ++k)
        {
            give(static_cast<int>(2 + 2 * k), legPiece(k, 0));
            give(static_cast<int>(3 + 2 * k), legPiece(k, 1));
            give(FootBone(k), legPiece(k, 2));
            for (int toe = 0; toe < kToes; ++toe)
            {
                give(ToeBone(k, toe), legPiece(k, 2));
            }
        }
        for (size_t k = 0; k < m_arms.size(); ++k)
        {
            give(ArmBone(k), static_cast<int>(2 + 3 * legs + k));
        }
        if (jawed)
        {
            give(m_jawBone, 1);
        }
        std::vector<std::vector<glm::vec3>> flesh = FleshOf(pieceOf, count);

        std::vector<LimpBody::Piece> pieces(count);
        const float g = 9.81f;
        const float hullMass = 4.2f * m_bodyRadii.x * m_bodyRadii.y * m_bodyRadii.z * 250.0f;
        const glm::mat4& hull = m_skinning[0];
        const auto piece = [&](int index, int bone, int parent, const glm::vec3& pivot, const glm::vec3& end, float mass) -> LimpBody::Piece&
        {
            LimpBody::Piece& made = pieces[static_cast<size_t>(index)];
            made.bone = bone;
            made.frame = m_skinning[static_cast<size_t>(bone)];
            made.start = pivot;
            made.end = end;
            made.radius = m_legThick;
            made.mass = mass;
            made.parent = parent;
            if (index >= 2 && index < static_cast<int>(2 + 3 * legs))
            {
                // The joint itself inside it, however its skin is shared out
                for (const glm::vec3& way : {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)})
                {
                    flesh[static_cast<size_t>(index)].push_back(pivot + way * (m_legThick * 0.6f));
                    flesh[static_cast<size_t>(index)].push_back(pivot - way * (m_legThick * 0.6f));
                }
            }
            if (flesh[static_cast<size_t>(index)].size() >= 8)
            {
                made.solids = {std::move(flesh[static_cast<size_t>(index)])};
            }
            // About how it is held now
            const glm::vec3 along = Unit(end - pivot, glm::vec3(0.0f, -1.0f, 0.0f));
            const glm::vec3 up = std::abs(along.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(hull[2]);
            made.joint.pivot = pivot;
            made.joint.along = made.joint.restAlong = along;
            made.joint.front = made.joint.restFront = Unit(up - along * glm::dot(up, along), glm::vec3(1.0f, 0.0f, 0.0f));
            return made;
        };
        const glm::vec3 middle{hull[3]};
        LimpBody::Piece& trunk = piece(0, 0, -1, middle, middle + glm::vec3(0.0f, 0.1f, 0.0f), hullMass);
        trunk.radius = std::min({m_bodyRadii.x, m_bodyRadii.y, m_bodyRadii.z});
        // Its hull in slices, as hollow as it is
        trunk.solids.clear();
        for (std::vector<glm::vec3>& slice : HitPieces(m_rest, m_weights, 0, 5))
        {
            for (glm::vec3& at : slice)
            {
                at = glm::vec3(hull * glm::vec4(at, 1.0f));
            }
            if (slice.size() >= 8)
            {
                trunk.solids.push_back(std::move(slice));
            }
        }
        {
            const glm::vec3 neck{m_skinning[1][3]};
            LimpBody::Piece& head = piece(1, 1, 0, neck, neck - glm::vec3(m_skinning[1][2]) * (m_bodyHeight * 0.08f), hullMass * 0.12f);
            head.joint.aside = head.joint.bend = 1.15f;
            head.joint.twist = 0.5f;
        }
        float whole = hullMass * 1.12f;
        const float legMass = glm::pi<float>() * m_legThick * m_legThick * 500.0f;
        for (size_t k = 0; k < legs; ++k)
        {
            const glm::vec3 hip{m_skinning[2 + 2 * k][3]};
            const glm::vec3 knee{m_skinning[3 + 2 * k][3]};
            const glm::vec3 ankle{m_skinning[static_cast<size_t>(FootBone(k))][3]};
            const float upper = std::max(legMass * m_legs[k].upper, hullMass * 0.09f);
            const float lower = std::max(legMass * m_legs[k].lower * 0.7f, upper * 0.5f);
            LimpBody::Piece& thigh = piece(legPiece(k, 0), static_cast<int>(2 + 2 * k), 0, hip, knee, upper);
            thigh.joint.aside = 1.2f;
            thigh.joint.bend = 1.9f;
            thigh.joint.twist = 1.2f;
            thigh.grip = 0.35f;
            LimpBody::Piece& shin = piece(legPiece(k, 1), static_cast<int>(3 + 2 * k), legPiece(k, 0), knee, ankle, lower);
            const glm::vec3 about = glm::cross(Unit(knee - hip, glm::vec3(0.0f, 1.0f, 0.0f)), shin.joint.along);
            if (glm::length(about) > 0.03f)
            {
                shin.Fold(knee - hip, glm::normalize(about), 1.4f);
            }
            shin.joint.aside = 0.1f;
            shin.joint.bend = 1.3f;
            shin.joint.twist = 0.12f;
            shin.grip = 0.25f;
            LimpBody::Piece& foot = piece(legPiece(k, 2), FootBone(k), legPiece(k, 1), ankle, ankle - glm::vec3(0.0f, m_legThick, 0.0f), lower * 0.35f);
            foot.joint.aside = foot.joint.bend = 1.0f;
            foot.joint.twist = 0.3f;
            foot.grip = 0.2f;
            whole += upper + lower * 1.35f;
        }
        for (size_t k = 0; k < m_arms.size(); ++k)
        {
            const int index = static_cast<int>(2 + 3 * legs + k);
            const glm::vec3 shoulder{hull * glm::vec4(m_arms[k].shoulder, 1.0f)};
            glm::vec3 far = shoulder - glm::vec3(0.0f, m_bodyHeight * 0.1f, 0.0f);
            float most = 0.0f;
            for (const glm::vec3& at : flesh[static_cast<size_t>(index)])
            {
                if (const float d = glm::distance(at, shoulder); d > most)
                {
                    most = d;
                    far = at;
                }
            }
            LimpBody::Piece& arm = piece(index, ArmBone(k), 0, shoulder, far, hullMass * 0.05f);
            arm.joint.aside = arm.joint.bend = 1.0f;
            arm.joint.twist = 0.4f;
        }
        // Over the way it was going, or, standing, onto its face, its back or a side. The legs on
        // that side give first, and it goes over them
        const glm::vec3 over = FallsToward();
        const glm::vec3 about = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), over);
        std::vector<float> reach(legs, 0.0f);
        glm::vec3 base{0.0f};
        float widest = 0.1f;
        for (size_t k = 0; k < legs; ++k)
        {
            base += pieces[static_cast<size_t>(legPiece(k, 2))].start / static_cast<float>(legs);
        }
        for (size_t k = 0; k < legs; ++k)
        {
            reach[k] = glm::dot(pieces[static_cast<size_t>(legPiece(k, 2))].start - base, over);
            widest = std::max(widest, std::abs(reach[k]));
        }
        const float tips = 0.32f * std::sqrt(g / std::max(m_bodyHeight, 1.0f));
        const bool moving = m_livingBefore.size() == m_skinning.size() && m_livingNow.size() == m_skinning.size();
        for (size_t p = 0; p < count; ++p)
        {
            LimpBody::Piece& made = pieces[p];
            const float length = glm::distance(made.start, made.end);
            const bool leg = p >= 2 && p < 2 + 3 * legs;
            const int part = leg ? static_cast<int>((p - 2) % 3) : -1;
            made.joint.friction = 0.025f * made.mass * g * length;
            made.brace = leg && part < 2 ? 0.5f * whole / static_cast<float>(std::max<size_t>(legs, 1)) * g * length : 0.4f * made.mass * g * length;
            made.GoOn(moving ? m_livingBefore[static_cast<size_t>(made.bone)] : made.frame, moving ? m_livingSeconds : 0.0f, m_velocity, 14.0f, 3.0f);
            if (leg)
            {
                made.holds = glm::mix(2.4f, 0.4f, glm::smoothstep(-0.5f, 0.6f, reach[(p - 2) / 3] / widest));
            }
            if (part != 2)
            {
                made.velocity += glm::cross(about * tips, made.Middle() - base);
                made.spin += about * tips;
            }
        }
        m_limp.Start(m_physics, pieces, true, 1.6f);
        for (size_t k = 0; k < legs; ++k)
        {
            for (int toe = 0; toe < kToes; ++toe)
            {
                m_limp.Carry(ToeBone(k, toe), FootBone(k), m_skinning[static_cast<size_t>(ToeBone(k, toe))], m_skinning[static_cast<size_t>(FootBone(k))]);
            }
        }
        m_landed = false;
        m_fallFastest = 0.0f;
        m_hullWas = m_skinning[0][3].y;
    }
    m_limp.Update(m_physics, dt);
    m_limp.Read(m_skinning);
    if (jawed)
    {
        m_gape = GapeClear(world, m_skinning[1], m_gape, 0.7f);
        m_skinning[static_cast<size_t>(m_jawBone)] = m_skinning[1] * glm::translate(glm::mat4(1.0f), m_jawHinge) *
                                                      glm::rotate(glm::mat4(1.0f), -m_gape * 0.7f, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::translate(glm::mat4(1.0f), -m_jawHinge);
    }
    const glm::vec3 centre{m_skinning[0][3]};
    m_position.x = centre.x;
    m_position.z = centre.z;
    m_head = glm::vec3(m_skinning[1] * glm::vec4(0.0f, 0.0f, -m_bodyHeight * 0.06f, 1.0f));
    // Its hull hitting the ground, at once or let down onto its legs, and the rest of it after
    std::vector<LimpBody::Knock> knocks = m_limp.TakeKnocks();
    const float falling = dt > 0.0f ? (centre.y - m_hullWas) / dt : 0.0f;
    m_hullWas = centre.y;
    m_fallFastest = std::min(m_fallFastest, falling);
    if (!m_landed && m_fallFastest < -1.5f && falling > m_fallFastest * 0.25f && centre.y < m_position.y + m_bodyHeight * 0.4f)
    {
        knocks.push_back({0, centre, std::max(-m_fallFastest, 3.1f)});
    }
    for (const LimpBody::Knock& knock : knocks)
    {
        if (knock.bone == 0 && !m_landed && knock.speed > 3.0f)
        {
            m_landed = true;
            // Its legs, left standing, buckle over sideways, each the way it leans
            for (size_t k = 0; k < m_legs.size(); ++k)
            {
                const glm::vec3 hip{m_skinning[2 + 2 * k][3]};
                const glm::vec3 knee{m_skinning[3 + 2 * k][3]};
                const glm::vec3 foot{m_skinning[static_cast<size_t>(FootBone(k))][3]};
                const glm::vec3 aside = Unit(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), knee - hip), glm::vec3(1.0f, 0.0f, 0.0f));
                const float leans = glm::dot(knee - (hip + foot) * 0.5f, aside);
                const float side = std::abs(leans) > 0.2f ? glm::sign(leans) : k % 2 == 0 ? 1.0f : -1.0f;
                const glm::vec3 push = aside * (side * 0.42f * std::sqrt(9.81f * std::max(knee.y - foot.y, 1.0f)));
                m_limp.Pull(m_physics, static_cast<int>(2 + 2 * k), push * 0.6f);
                m_limp.Pull(m_physics, static_cast<int>(3 + 2 * k), push * 0.6f);
            }
            m_slamsDown.push_back(knock.at - glm::vec3(0.0f, std::min(m_bodyRadii.y, m_bodyRadii.x), 0.0f));
        }
        else if (knock.speed > 4.0f && m_footfalls.size() < 16)
        {
            m_footfalls.push_back(knock.at - glm::vec3(0.0f, m_legThick, 0.0f));
        }
    }
}

void Giant::PoseDeadSwimmer(const GiantWorld& world, float dt, std::vector<glm::mat4>& frames)
{
    const int N = m_spineBones;
    // A link of its spine a piece, each joined to the one before it
    if (!m_limp.Active() && static_cast<int>(m_spineAt.size()) == N && N >= 2)
    {
        // Nothing left of what was solid of it alive
        for (BoneBox& box : m_boxes)
        {
            if (box.solid.IsValid())
            {
                m_physics.DestroyBody(box.solid);
                box.solid = BodyHandle{};
            }
        }
        std::vector<int> pieceOf(m_skinning.size(), 0);
        for (int k = 0; k < N; ++k)
        {
            pieceOf[static_cast<size_t>(k)] = std::min(k, N - 2);
        }
        std::vector<std::vector<glm::vec3>> flesh = FleshOf(pieceOf, static_cast<size_t>(N - 1));
        const bool moving = m_livingBefore.size() == m_skinning.size();
        std::vector<LimpBody::Piece> pieces;
        for (int k = 0; k + 1 < N; ++k)
        {
            const size_t at = static_cast<size_t>(k);
            LimpBody::Piece link;
            link.bone = k;
            link.frame = m_skinning[at];
            link.start = m_spineAt[at];
            link.end = m_spineAt[at + 1];
            link.radius = (at < m_radius.size() ? m_radius[at] : 1.0f) * 0.8f;
            if (flesh[at].size() >= 8)
            {
                link.solids = {std::move(flesh[at])};
            }
            const float length = glm::distance(link.start, link.end);
            link.mass = glm::pi<float>() * link.radius * link.radius * std::max(length, 0.1f) * 400.0f;
            link.mass = k > 0 ? std::max(link.mass, pieces.back().mass * 0.3f) : link.mass;
            link.parent = k - 1;
            const glm::vec3 along = Unit(link.end - link.start, glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::vec3 up = std::abs(along.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            link.joint.pivot = link.start;
            link.joint.along = along;
            link.joint.front = Unit(up - along * glm::dot(up, along), up);
            link.joint.restAlong = k > 0 ? Unit(m_spineAt[at] - m_spineAt[at - 1], along) : along;
            link.joint.restFront = Unit(link.joint.front - link.joint.restAlong * glm::dot(link.joint.front, link.joint.restAlong), up);
            link.joint.aside = link.joint.bend = 0.5f;
            link.joint.twist = 0.12f;
            link.joint.friction = 0.12f * link.mass * 9.81f * length;
            link.GoOn(moving ? m_livingBefore[at] : link.frame, moving ? m_livingSeconds : 0.0f, m_velocity, 10.0f, 2.0f);
            pieces.push_back(std::move(link));
        }
        m_limp.Start(m_physics, pieces, true);
        m_limp.Carry(N - 1, N - 2, m_skinning[static_cast<size_t>(N - 1)], m_skinning[static_cast<size_t>(N - 2)]);
    }
    if (m_limp.Active())
    {
        m_limp.Float(m_physics, world.water ? LimpBody::Water([&](const glm::vec3& at, float& surface, glm::vec3&) { return world.water(at, surface); }) : LimpBody::Water(),
                     m_form == Form::Armoured, dt);
        m_limp.Update(m_physics, dt);
        m_limp.Read(m_skinning);
        m_limp.TakeKnocks();
    }
    for (int k = 0; k < N; ++k)
    {
        frames[static_cast<size_t>(k)] = m_skinning[static_cast<size_t>(k)] * glm::inverse(m_restInverse[static_cast<size_t>(k)]);
    }
    m_position = glm::vec3(frames[0][3]);
}

// The mind

bool Giant::Sees(const GiantWorld& world, const GiantSensed& who) const
{
    if (!who.alive || who.roofed)
    {
        return false;
    }
    const glm::vec3 chest = who.feet + glm::vec3(0.0f, who.height * 0.7f, 0.0f);
    const float away = glm::distance(m_head, chest);
    if (m_kind == GiantKind::Swimmer)
    {
        if (!who.inWater || away > 80.0f)
        {
            return false;
        }
        // Felt along its side, wherever its head is
        if (NearBody(chest, 0.0f) < 3.5f)
        {
            return true;
        }
    }
    else if (away > 300.0f)
    {
        return false;
    }
    const glm::vec3 ahead = Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 to = chest - m_head;
    if (glm::dot(glm::normalize(glm::vec3(to.x, 0.0f, to.z) + glm::vec3(1e-4f)), ahead) < -0.35f)
    {
        return false;
    }
    return !world.clear || world.clear(m_head, chest);
}

void Giant::Steer(const GiantWorld& world, const glm::vec3& goal, float speed, float dt, const glm::vec3* faceTo)
{
    glm::vec3 wanted = goal;
    const glm::vec2 fromMiddle = glm::vec2(m_position.x, m_position.z) - world.middle;
    if (glm::length(fromMiddle) > world.reach)
    {
        wanted = glm::vec3(world.middle.x, m_position.y, world.middle.y);
    }
    // Getting no nearer
    m_steerClock += dt;
    if (world.builtUp && m_kind == GiantKind::Walker)
    {
        const float distance = Flat(m_position, wanted);
        if (m_steerClock >= m_detourUntil)
        {
            if (distance < m_bestDistance - 4.0f || m_steerClock - m_progressSince > 30.0f)
            {
                m_bestDistance = distance;
                m_progressSince = m_steerClock;
            }
            else if (m_steerClock - m_progressSince > 6.0f && distance > 20.0f)
            {
                const float out = m_bodyHeight * 0.62f + m_bodyRadii.z + 12.0f;
                const float tall = std::max(m_bodyHeight - m_bodyRadii.y * 1.4f - 4.0f, 0.0f); // What it steps over
                float best = 1.0e9f;
                for (int k = 0; k < 16; ++k)
                {
                    const float a = kTau * static_cast<float>(k) / 16.0f;
                    const glm::vec3 at = m_position + glm::vec3(std::sin(a), 0.0f, std::cos(a)) * (out * 1.4f);
                    const glm::vec3 half = (m_position + at) * 0.5f;
                    if (world.builtUp(at.x, at.z) > tall || world.builtUp(half.x, half.z) > tall ||
                        glm::length(glm::vec2(at.x, at.z) - world.middle) > world.reach)
                    {
                        continue;
                    }
                    const float score = Flat(at, wanted);
                    if (score < best)
                    {
                        best = score;
                        m_detour = at;
                    }
                }
                if (best < 1.0e8f)
                {
                    m_detourUntil = m_steerClock + 10.0f;
                    m_goal = "finding a way round the buildings";
                }
                m_progressSince = m_steerClock;
                m_bestDistance = distance;
            }
        }
        if (m_steerClock < m_detourUntil)
        {
            if (Flat(m_position, m_detour) < 6.0f)
            {
                m_detourUntil = m_steerClock;
            }
            else
            {
                wanted = m_detour;
            }
        }
    }
    float bearing = std::atan2(-(wanted.x - m_position.x), -(wanted.z - m_position.z));
    // Round what is in its way
    if (world.builtUp)
    {
        // A strider's feet stand out round it as far as it is tall and more
        const float lookAhead = m_kind == GiantKind::Walker ? m_bodyHeight * 0.62f + m_bodyRadii.z + 6.0f : m_size * 0.4f + 8.0f;
        const float clears = m_kind == GiantKind::Walker ? std::max(m_bodyHeight - m_bodyRadii.y * 1.4f - 4.0f, 0.0f) : 0.0f;
        const auto blocked = [&](float angle)
        {
            for (const float along : {0.5f, 1.0f})
            {
                const glm::vec3 at = m_position + Yawed(angle) * glm::vec3(0.0f, 0.0f, -lookAhead * along);
                const float built = world.builtUp(at.x, at.z);
                if (built > 0.0f && (m_kind == GiantKind::Swimmer || built > clears))
                {
                    return true;
                }
                // And its own thickness either side
                if (m_kind == GiantKind::Swimmer && !m_radius.empty())
                {
                    const glm::vec3 side = Yawed(angle) * glm::vec3(m_radius.front() + 2.0f, 0.0f, 0.0f);
                    if (world.builtUp(at.x + side.x, at.z + side.z) > 0.0f || world.builtUp(at.x - side.x, at.z - side.z) > 0.0f)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        if (blocked(bearing))
        {
            for (const float off : {0.6f, -0.6f, 1.2f, -1.2f, 1.9f, -1.9f})
            {
                if (!blocked(bearing + off))
                {
                    bearing += off;
                    break;
                }
            }
        }
    }
    // A leviathan
    if (m_kind == GiantKind::Swimmer && world.clear && !m_spineAt.empty())
    {
        const glm::vec3 going = glm::normalize(wanted - m_head + glm::vec3(1e-4f));
        const float feel = std::max(m_radius.empty() ? 4.0f : m_radius.front() * 4.0f, 12.0f);
        if (!world.clear(m_head, m_head + going * feel))
        {
            const glm::vec3 side = glm::normalize(glm::cross(going, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-4f));
            const glm::vec3 up = glm::cross(side, going);
            for (const glm::vec3& way : {up, side, -side, -up, glm::normalize(up + side), glm::normalize(up - side)})
            {
                const glm::vec3 tryWay = glm::normalize(going + way * 1.2f);
                if (world.clear(m_head, m_head + tryWay * feel))
                {
                    wanted = m_head + tryWay * glm::distance(m_head, wanted);
                    bearing = std::atan2(-(wanted.x - m_position.x), -(wanted.z - m_position.z));
                    break;
                }
            }
        }
    }
    // Quicker round in a rush, as anything is going for something
    const float turnRate = m_kind == GiantKind::Walker ? 0.45f : m_mode == Mode::Strike ? 1.5f : 0.5f;
    // A leviathan does not turn on the spot
    if (m_kind == GiantKind::Swimmer)
    {
        const float off = Wrap(bearing - m_yaw);
        const float radius = speed / std::max(turnRate, 0.1f);
        if (std::abs(off) > 1.2f && Flat(m_head, wanted) < radius * 1.8f)
        {
            bearing = Wrap(m_yaw + (off > 0.0f ? 0.35f : -0.35f));
        }
    }
    const bool sidelong = faceTo != nullptr && m_kind == GiantKind::Walker && Flat(m_position, *faceTo) > 1.0f;
    const float faceBearing = sidelong ? std::atan2(-(faceTo->x - m_position.x), -(faceTo->z - m_position.z)) : bearing;
    // Never tighter than a body as thick as a leviathan's bends
    const float tightest = m_kind == GiantKind::Swimmer && !m_radius.empty() ? std::min(turnRate, std::max(glm::length(m_velocity), speed * 0.4f) / (m_radius.front() * 4.0f)) : turnRate;
    float turn = std::clamp(Wrap(faceBearing - m_yaw), -tightest * dt, tightest * dt);
    if (m_kind == GiantKind::Walker)
    {
        // Into a turn and out of it slowly, and never round past its own feet
        const float twist = turn > 0.0f ? -m_twistLeast : m_twistMost;
        const float room = std::clamp((glm::radians(48.0f) - twist) / glm::radians(24.0f), 0.0f, 1.0f);
        const float left = std::abs(Wrap(faceBearing - m_yaw));
        const float wantedRate = std::copysign(std::min(turnRate, left * 0.9f) * room, turn);
        m_turnRate += (wantedRate - m_turnRate) * std::min(dt * (room < 0.5f ? 6.0f : 1.8f), 1.0f);
        turn = m_turnRate * dt;
    }
    m_yaw = Wrap(m_yaw + turn);
    const float facing = std::cos(Wrap(bearing - m_yaw));
    float pace = sidelong ? speed * 0.75f : speed * glm::mix(m_kind == GiantKind::Swimmer ? 0.8f : 0.35f, 1.0f, std::max(facing, 0.0f));
    // A strider waits for its feet
    if (m_kind == GiantKind::Walker)
    {
        m_waitForFeet += (std::clamp(1.9f - m_lag, 0.3f, 1.0f) - m_waitForFeet) * std::min(dt * 1.5f, 1.0f);
        pace *= m_waitForFeet;
    }
    const glm::vec3 ahead = Yawed(sidelong ? bearing : m_yaw) * glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 velocity = ahead * pace;
    if (m_kind == GiantKind::Swimmer)
    {
        // Up and down slowly, its depth eased, but as steep as its rush needs
        const bool rush = m_mode == Mode::Strike || (m_mode == Mode::Hunt && m_flankPhase >= kIn);
        const bool rises = m_way == Way::Riser && m_mode == Mode::Strike && wanted.y > m_head.y;
        if (rises)
        {
            // Up more than along
            const float along = std::clamp(Flat(m_head, wanted) / std::max(wanted.y - m_head.y, 1.0f), 0.3f, 1.0f);
            velocity.x *= along;
            velocity.z *= along;
        }
        const float climb = rush ? std::max(pace * (rises ? 1.1f : 0.65f), 1.6f) : 1.6f;
        const float eager = rush ? pace / std::max(glm::distance(m_head, wanted), 4.0f) + 0.35f : 0.35f;
        velocity.y = std::clamp((wanted.y - m_position.y) * eager, -climb, climb);
    }
    if (m_kind == GiantKind::Swimmer && world.builtUp)
    {
        glm::vec3 push{0.0f};
        const float width = std::max(m_radius.empty() ? 3.0f : m_radius.front() * 2.5f, 6.0f);
        for (int k = 0; k < 8; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 8.0f;
            const glm::vec3 way{std::sin(a), 0.0f, std::cos(a)};
            const glm::vec3 at = m_head + way * width;
            const float top = world.builtUp(at.x, at.z) + (world.ground ? world.ground(at.x, at.z) : 0.0f);
            if (world.builtUp(at.x, at.z) > 0.0f && m_head.y < top + width * 0.5f)
            {
                push -= way;
            }
        }
        if (glm::length(push) > 0.1f)
        {
            velocity += glm::normalize(push) * m_speed * 1.5f;
            velocity.y += m_speed * 0.4f; // And up, over it where it can
        }
    }
    // Pushed off a building its feet would come down round
    if (m_kind == GiantKind::Walker && world.builtUp)
    {
        glm::vec3 push{0.0f};
        const float clearOf = m_bodyHeight * 0.62f;
        const float over = std::max(m_bodyHeight - m_bodyRadii.y * 1.4f - 4.0f, 0.0f); // What it steps over
        for (int k = 0; k < 8; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 8.0f;
            const glm::vec3 way{std::sin(a), 0.0f, std::cos(a)};
            const glm::vec3 at = m_position + way * clearOf;
            if (world.builtUp(at.x, at.z) > over)
            {
                push -= way;
            }
        }
        if (glm::length(push) > 0.1f)
        {
            velocity += glm::normalize(push) * std::max(pace, m_speed * 0.5f);
        }
    }
    m_velocity += (velocity - m_velocity) * std::min(dt * (m_kind == GiantKind::Swimmer && m_mode == Mode::Strike ? 2.6f : 1.2f), 1.0f);
    m_position += m_velocity * dt;
    if (m_kind == GiantKind::Walker)
    {
        if (world.ground)
        {
            m_position.y = world.ground(m_position.x, m_position.z);
        }
    }
    else if (world.water && world.ground)
    {
        // Between the sea's floor and its surface
        float surface = 0.0f;
        const float floor = world.ground(m_position.x, m_position.z);
        const float r = m_radius.empty() ? 2.0f : m_radius.front();
        if (world.water(glm::vec3(m_position.x, floor + 0.5f, m_position.z), surface) > 0.0f)
        {
            // Up to just under the surface surfacing
            const bool up = m_surfaceUntil > 0.0f || m_mode == Mode::Strike || m_mode == Mode::Hold;
            const float top = up ? surface - r * 0.2f : surface - r - 1.5f;
            m_position.y = std::clamp(m_position.y, floor + r + 1.0f, std::max(top, floor + r + 1.0f));
        }
        else
        {
            m_position.y = std::max(m_position.y, floor + r + 1.0f);
        }
    }
}

void Giant::Enter(Mode mode, float time, const char* goal)
{
    if (mode != Mode::Linger)
    {
        m_windowPass = 0;
    }
    if (mode == Mode::Hunt && m_mode != Mode::Hunt && m_flankPhase > kIn)
    {
        m_flankPhase = kOff;
    }
    if (mode != Mode::Feel && mode != Mode::Hold)
    {
        m_reachingIn = false;
    }
    if (m_mode != mode)
    {
        PRED_LOG_DEBUG(AI, "Giant: {} -> {} ({})", ModeName(m_mode), ModeName(mode), goal);
        // Waiting about a place
        if (mode == Mode::Linger && m_mode != Mode::Strike && m_mode != Mode::Feel)
        {
            m_waitSince = time;
            m_lingerSpot = m_targetAt; // Where it waits worked out afresh
        }
        m_mode = mode;
        m_modeSince = time;
    }
    m_goal = goal;
}

// What a leviathan does with the whole of its body

float Giant::NearBody(const glm::vec3& point, float from) const
{
    float nearest = 1.0e9f;
    for (size_t k = static_cast<size_t>(from * static_cast<float>(m_spineAt.size())); k < m_spineAt.size() && k < m_radius.size(); ++k)
    {
        nearest = std::min(nearest, glm::distance(point, m_spineAt[k]) - m_radius[k]);
    }
    return nearest;
}

void Giant::Watched(const GiantWorld& world, const GiantSensed& who, float time, float dt)
{
    // Which of it, head to tail, is in front of their eyes, near enough to be made out and not behind anything
    constexpr float kMurk = 60.0f;
    if (time >= m_nextLookAt && !m_spineAt.empty())
    {
        m_nextLookAt = time + 0.2f;
        const glm::vec3 eye = who.feet + glm::vec3(0.0f, who.height * 0.9f, 0.0f);
        const glm::vec3 look = glm::normalize(who.look + glm::vec3(1e-5f));
        int seen = 0;
        int all = 0;
        for (size_t k = 0; k < m_spineAt.size(); k += 2)
        {
            ++all;
            const glm::vec3 to = m_spineAt[k] - eye;
            const float away = glm::length(to);
            if (away < kMurk && glm::dot(to, look) > away * std::cos(glm::radians(52.0f)) &&
                (!world.clear || world.clear(eye, m_spineAt[k] - to / std::max(away, 0.1f) * std::min(m_radius[std::min(k, m_radius.size() - 1)] * 1.2f, away * 0.5f))))
            {
                ++seen;
            }
        }
        m_seenShare = static_cast<float>(seen) / static_cast<float>(std::max(all, 1));
    }
    m_seenFor = m_seenShare > 0.0f ? m_seenFor + dt : 0.0f;
}

void Giant::TailSweep(const std::vector<GiantSensed>& people, float time)
{
    constexpr float kLands = 0.78f;
    if (m_signal == kTail)
    {
        const float at = time - m_signalSince;
        if (at >= kLands && !m_sweepLanded)
        {
            m_sweepLanded = true;
            for (const GiantSensed& who : people)
            {
                const glm::vec3 chest = who.feet + glm::vec3(0.0f, 0.9f, 0.0f);
                if (!who.alive || who.roofed || !who.inWater || NearBody(chest, 0.5f) > 4.5f)
                {
                    continue;
                }
                size_t nearest = m_spineAt.size() / 2;
                for (size_t k = nearest; k < m_spineAt.size(); ++k)
                {
                    nearest = glm::distance(m_spineAt[k], chest) < glm::distance(m_spineAt[nearest], chest) ? k : nearest;
                }
                Blow blow;
                blow.player = who.id;
                blow.at = m_spineAt[nearest];
                blow.damage = 12.0f + 10.0f * m_annoyed;
                blow.push = glm::normalize(chest - m_spineAt[nearest] + glm::vec3(0.0f, 0.3f, 0.01f)) * 12.0f;
                m_blows.push_back(blow);
            }
        }
        if (at > 2.0f)
        {
            m_signal = 0;
        }
        return;
    }
    if (time < m_nextSweepAt || Lying() || (m_target < 0 && m_annoyed < 0.2f) || (m_mode == Mode::Strike && !m_struck))
    {
        return;
    }
    // Somebody by the back half of it
    for (const GiantSensed& who : people)
    {
        if (who.alive && who.inWater && !who.roofed && NearBody(who.feet + glm::vec3(0.0f, 0.9f, 0.0f), 0.55f) < 3.2f)
        {
            m_signal = kTail;
            m_signalSince = time;
            m_sweepLanded = false;
            m_nextSweepAt = time + 9.0f;
            return;
        }
    }
}

bool Giant::FleeHurt(const GiantWorld& world, float time, float dt)
{
    m_hurtLately = std::max(m_hurtLately - m_maxHealth * 0.008f * dt, 0.0f);
    if (time >= m_fleeUntil)
    {
        return false;
    }
    if (m_mode != Mode::Roam)
    {
        m_strike = 0.0f;
        m_rushStarted = false;
        m_target = -1;
        Enter(Mode::Roam, time, "hurt; off into the deep");
        for (auto& [id, aware] : m_aware)
        {
            aware = 0.0f;
        }
        m_blindUntil = m_fleeUntil;
        m_call = true;
    }
    m_goal = "hurt; off into the deep";
    glm::vec3 away{m_position.x - m_fleeFrom.x, 0.0f, m_position.z - m_fleeFrom.z};
    away = glm::length(away) > 1.0f ? glm::normalize(away) : Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, -1.0f);
    Steer(world, m_position + away * 80.0f + glm::vec3(0.0f, -14.0f, 0.0f), m_speed * 2.3f, dt);
    m_lookAt = m_position + away * 60.0f;
    m_haveRoam = false;
    return true;
}

bool Giant::LieInWait(const GiantWorld& world, const std::vector<GiantSensed>& people, float time, float dt)
{
    if (m_way != Way::Lier || m_mode != Mode::Roam || m_surfaceUntil > 0.0f || !world.ground || !world.water)
    {
        m_signal = m_signal == kLying ? 0 : m_signal;
        return false;
    }
    const float r = m_radius.empty() ? 2.0f : m_radius.front();
    if (Lying())
    {
        m_goal = "lying in the silt, waiting";
        m_velocity *= std::max(1.0f - dt * 1.5f, 0.0f);
        m_position += m_velocity * dt;
        const float floor = world.ground(m_position.x, m_position.z);
        m_position.y += (floor + r * 0.15f - m_position.y) * std::min(dt * 0.5f, 1.0f);
        m_lookAt = m_position + Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, -40.0f);
        if (m_lieEase < 0.95f)
        {
            return true;
        }
        for (const GiantSensed& who : people)
        {
            const glm::vec3 chest = who.feet + glm::vec3(0.0f, 0.9f, 0.0f);
            const float off = who.alive && who.inWater && !who.roofed ? NearBody(chest, 0.0f) : 1.0e9f;
            // Over its head, or by any of it
            if (off < 6.0f || (off < 30.0f && glm::distance(chest, m_head) < r + 15.0f))
            {
                m_signal = 0;
                m_looked = true;
                m_target = who.id;
                m_targetAt = who.feet;
                m_lastSeen = time;
                m_strikeAt = chest;
                m_haveLie = false;
                Enter(Mode::Strike, time, "up out of the silt at them");
                m_strike = 0.0f;
                m_struck = false;
                m_call = true;
                return false;
            }
        }
        if (time > m_lieUntil)
        {
            m_signal = 0;
            m_haveLie = false;
        }
        return true;
    }
    if (!m_haveLie)
    {
        // Somewhere flat, clear and deep enough, by where people are if there are any
        SeededRandom random(static_cast<uint64_t>(m_seed) * 31ull + static_cast<uint64_t>(time * 10.0f));
        for (int tries = 0; tries < 10 && !m_haveLie; ++tries)
        {
            const float a = random.Range(0.0f, kTau);
            glm::vec2 at = world.middle + glm::vec2(std::cos(a), std::sin(a)) * (world.reach * random.Range(0.2f, 0.75f));
            if (!people.empty() && random.Unit() < 0.7f)
            {
                const GiantSensed& who = people[static_cast<size_t>(random.Unit() * static_cast<float>(people.size())) % people.size()];
                at = glm::vec2(who.feet.x, who.feet.z) + glm::vec2(std::cos(a), std::sin(a)) * random.Range(45.0f, 85.0f);
            }
            const float floor = world.ground(at.x, at.y);
            float surface = 0.0f;
            bool good = world.water({at.x, floor + 0.5f, at.y}, surface) > r * 2.0f + 6.0f;
            for (int k = 0; k < 8 && good; ++k)
            {
                const float b = kTau * static_cast<float>(k) / 8.0f;
                const glm::vec2 p = at + glm::vec2(std::cos(b), std::sin(b)) * (m_size * 0.5f);
                good = std::abs(world.ground(p.x, p.y) - floor) < m_size * 0.12f && (!world.builtUp || world.builtUp(p.x, p.y) <= 0.0f);
            }
            if (good)
            {
                m_haveLie = true;
                m_lieAt = {at.x, floor + r + 1.0f, at.y};
                m_lieUntil = time + 60.0f;
            }
        }
        if (!m_haveLie)
        {
            return false;
        }
    }
    // Never where somebody would see it settle
    bool seen = false;
    for (const GiantSensed& who : people)
    {
        seen = seen || (who.alive && who.inWater && glm::distance(who.feet, m_head) < 38.0f);
    }
    if (seen || time > m_lieUntil)
    {
        m_haveLie = false;
        return false;
    }
    Steer(world, m_lieAt, m_speed * 0.9f, dt);
    m_goal = "looking for somewhere to lie";
    m_lookAt = m_position + Yawed(m_yaw) * glm::vec3(0.0f, -8.0f, -40.0f);
    if (Flat(m_position, m_lieAt) < 14.0f)
    {
        m_signal = kLying;
        m_signalSince = time;
        m_lieUntil = time + 240.0f + static_cast<float>(m_seed % 120u);
    }
    // Still watching as it goes
    return m_target < 0;
}

void Giant::Think(const GiantWorld& world, const std::vector<GiantSensed>& people, float time, float dt)
{
    m_shownOnly = false;
    // Dead: still
    if (m_mode == Mode::Dead)
    {
        m_velocity *= std::max(1.0f - dt * 0.8f, 0.0f);
        if (m_kind == GiantKind::Swimmer && world.water && world.ground)
        {
            float surface = 0.0f;
            const float floor = world.ground(m_position.x, m_position.z);
            if (world.water(glm::vec3(m_position.x, floor + 0.5f, m_position.z), surface) > 0.0f)
            {
                const float r = m_radius.empty() ? 2.0f : m_radius.front();
                m_position.y = std::min(m_position.y + dt * 0.5f, surface - r * 0.3f);
            }
        }
        m_position += glm::vec3(m_velocity.x, 0.0f, m_velocity.z) * dt;
        m_shownAt = m_position;
        m_shownYaw = m_yaw;
        return;
    }
    for (const GiantSensed& who : people)
    {
        auto found = std::find_if(m_aware.begin(), m_aware.end(), [&](const auto& a) { return a.first == who.id; });
        if (found == m_aware.end())
        {
            m_aware.push_back({who.id, 0.0f});
            found = m_aware.end() - 1;
        }
        if (!Lying() && time > m_blindUntil && Sees(world, who))
        {
            const float away = glm::distance(m_head, who.feet);
            const float range = m_kind == GiantKind::Swimmer ? 80.0f : 300.0f;
            const float moving = std::min(glm::length(who.velocity) / 3.0f, 1.0f);
            const float lit = m_kind == GiantKind::Swimmer ? 1.0f : 0.4f + 0.6f * who.light;
            // In its light there is no missing them
            const float caught = InBeam(who.feet + glm::vec3(0.0f, who.height * 0.6f, 0.0f)) ? 2.2f : 0.0f;
            const float rate = (1.0f - away / range) * (0.35f + 0.65f * moving) * (who.height < 1.3f ? 0.55f : 1.0f) * lit + caught;
            found->second = std::min(found->second + rate * dt * 0.55f, 1.5f);
            if (found->second >= 1.0f && (m_target < 0 || m_target == who.id))
            {
                m_target = who.id;
                m_targetAt = who.feet;
                m_lastSeen = time;
            }
        }
        else
        {
            found->second = std::max(found->second - dt * 0.05f, 0.0f);
        }
    }
    if (Talk(world, people, time, dt))
    {
        return;
    }
    const GiantSensed* target = nullptr;
    const GiantSensed* held = nullptr;
    for (const GiantSensed& who : people)
    {
        if (who.id == m_target && who.alive)
        {
            target = &who;
        }
        if (who.id == m_holding)
        {
            held = &who;
        }
    }
    if (target == nullptr && m_target >= 0 && m_holding < 0)
    {
        m_target = -1;
    }
    m_annoyed = std::max(m_annoyed - dt * 0.01f, 0.0f);
    m_hunger = std::min(m_hunger + dt * 0.004f, 1.0f);
    if (m_kind == GiantKind::Swimmer)
    {
        TailSweep(people, time);
        if (target != nullptr)
        {
            Watched(world, *target, time, dt);
        }
        if (FleeHurt(world, time, dt) || LieInWait(world, people, time, dt))
        {
            m_shownAt = m_position;
            m_shownYaw = m_yaw;
            return;
        }
    }
    // Now and then
    if (m_kind == GiantKind::Swimmer)
    {
        if (m_surfaceUntil > 0.0f && time > m_surfaceUntil)
        {
            m_surfaceUntil = -1.0f;
            m_nextSurfaceAt = time + 360.0f + static_cast<float>(m_seed % 300u);
        }
        if (m_mode == Mode::Roam && m_surfaceUntil < 0.0f && time > m_nextSurfaceAt)
        {
            m_surfaceUntil = time + 30.0f;
        }
    }
    const float reachOver = m_kind == GiantKind::Walker ? m_bodyHeight * 0.55f : 7.0f;
    // Being looked at, from a way off, a strider stands dead still
    m_frozen = false;
    m_peekWanted = 0.0f;
    if (m_kind == GiantKind::Walker && m_mode != Mode::Dead && m_mode != Mode::Hold && m_mode != Mode::Strike)
    {
        const glm::vec3 near = target != nullptr ? target->feet : m_targetAt;
        const bool known = target != nullptr || m_mode == Mode::Linger || m_mode == Mode::Feel;
        if (known && Flat(m_position, near) < m_bodyHeight * 1.6f && m_mode != Mode::Roam)
        {
            m_peekWanted = 1.0f;
        }
    }
    if (m_kind == GiantKind::Walker && target != nullptr && m_annoyed < 0.3f && time - m_lastHurt > 90.0f &&
        (m_mode == Mode::Approach || m_mode == Mode::Notice || m_mode == Mode::Roam))
    {
        const glm::vec3 eye = target->feet + glm::vec3(0.0f, target->height * 0.9f, 0.0f);
        const glm::vec3 to = m_head - eye;
        const float away = glm::length(to);
        const bool watched = away > 40.0f && glm::dot(to / std::max(away, 1e-3f), glm::normalize(target->look + glm::vec3(1e-5f))) > std::cos(glm::radians(14.0f));
        if (watched && time > m_freezeDecidedUntil)
        {
            // Its own way, from its seed
            uint32_t h = m_seed * 2654435761u + static_cast<uint32_t>(++m_freezeLooks) * 40503u;
            h ^= h >> 15;
            h *= 0x2C1B3C6Du;
            h ^= h >> 12;
            const bool freezer = ((m_seed * 2246822519u) >> 28) < 9u;
            m_freezeNow = freezer && (h % 100u) < 65u;
            m_freezeDecidedUntil = time + 40.0f;
        }
        m_frozen = watched && m_freezeNow;
        if (m_frozen)
        {
            Enter(Mode::Notice, time, "standing dead still while it is looked at");
            m_modeSince = time; // Held here as long as it is watched
            m_velocity *= std::max(1.0f - dt * 4.0f, 0.0f);
            m_lookAt = eye;
            m_shownAt = m_position;
            m_shownYaw = m_yaw;
            return;
        }
    }
    const bool seenNow = target != nullptr && time - m_lastSeen < 0.5f;
    const bool givenUp = m_kind == GiantKind::Swimmer && target != nullptr && time < m_giveUpUntil && Flat(target->feet, m_giveUpAt) < 14.0f;
    // Not out of a strike at them
    if (m_mode != Mode::Hold && m_mode != Mode::Strike && m_mode != Mode::Feel && target != nullptr && target->roofed)
    {
        Enter(Mode::Linger, time, "waiting about where they went in");
    }
    else if (m_mode != Mode::Hold && target != nullptr && m_kind == GiantKind::Swimmer && !target->inWater)
    {
        Enter(Mode::Linger, time, "circling where they left the water");
    }
    else if (m_mode != Mode::Hold && m_mode != Mode::Strike && givenUp)
    {
        Enter(Mode::Linger, time, "cannot get at it there; drawn off, waiting for it to come out");
    }

    switch (m_mode)
    {
    case Mode::Roam:
    {
        m_goal = m_surfaceUntil > 0.0f ? "up at the surface" : "going about";
        // Back to where it lost somebody, to see whether they have come out
        if (m_comeBackAt >= 0.0f && time >= m_comeBackAt)
        {
            m_roamTo = glm::vec3(m_comeBackTo.x, m_position.y, m_comeBackTo.z);
            m_haveRoam = true;
            m_goal = "coming back to see whether it has come out";
            if (Flat(m_position, m_comeBackTo) < m_bodyHeight * 0.8f)
            {
                m_comeBackAt = -2.0f;
                m_targetAt = m_comeBackTo;
                Enter(Mode::Notice, time, "back where it went in; looking for it");
            }
        }
        else if (!m_haveRoam || Flat(m_position, m_roamTo) < 15.0f)
        {
            SeededRandom random(static_cast<uint64_t>(m_seed) + static_cast<uint64_t>(time * 10.0f));
            const float a = random.Range(0.0f, kTau);
            const float r = world.reach * random.Range(0.3f, 0.9f);
            m_roamTo = glm::vec3(world.middle.x + std::cos(a) * r, m_position.y, world.middle.y + std::sin(a) * r);
            // More often than not, somewhere it could come across people
            if (m_kind == GiantKind::Walker && !people.empty() && random.Unit() < 0.6f)
            {
                const GiantSensed& who = people[static_cast<size_t>(random.Unit() * static_cast<float>(people.size())) % people.size()];
                const float near = m_bodyHeight * random.Range(1.2f, 2.6f) + 30.0f;
                m_roamTo = glm::vec3(who.feet.x + std::cos(a) * near, m_position.y, who.feet.z + std::sin(a) * near);
            }
            if (m_kind == GiantKind::Swimmer && world.ground && world.water)
            {
                float surface = 0.0f;
                const float floor = world.ground(m_roamTo.x, m_roamTo.z);
                const float depth = world.water(glm::vec3(m_roamTo.x, floor + 0.5f, m_roamTo.z), surface);
                m_roamTo.y = depth > 0.0f ? floor + depth * random.Range(0.3f, 0.7f) : m_position.y;
            }
            m_haveRoam = true;
        }
        glm::vec3 goal = m_roamTo;
        if (m_surfaceUntil > 0.0f)
        {
            goal.y += 1000.0f; // Held to the surface by Steer
        }
        Steer(world, goal, m_speed, dt);
        m_lookAt = m_position + Yawed(m_yaw) * glm::vec3(0.0f, -5.0f, -60.0f);
        if (m_searches)
        {
            // Its light worked slowly over the ground, side to side, near and far
            const float phase = static_cast<float>(m_seed % 31u);
            const float side = 0.95f * std::sin(time * 0.31f + phase) + 0.2f * std::sin(time * 0.83f);
            const float out = m_bodyHeight * (1.35f + 0.65f * std::sin(time * 0.19f + phase * 1.7f)) + 8.0f;
            m_lookAt = m_position + Yawed(m_yaw - side) * glm::vec3(0.0f, 0.0f, -out);
            m_lookAt.y = world.ground ? world.ground(m_lookAt.x, m_lookAt.z) : m_position.y;
        }
        for (const auto& [id, aware] : m_aware)
        {
            if (aware > 0.4f)
            {
                for (const GiantSensed& who : people)
                {
                    if (who.id == id)
                    {
                        m_targetAt = who.feet;
                    }
                }
                Enter(Mode::Notice, time, "has seen something; looking");
            }
        }
        if (target != nullptr)
        {
            Enter(Mode::Approach, time, "coming to look at what it has found");
            m_call = true;
        }
        break;
    }
    case Mode::Notice:
    {
        if (m_kind == GiantKind::Swimmer)
        {
            const glm::vec3 to = m_targetAt - m_head;
            const glm::vec3 on = m_position + glm::normalize(glm::vec3(to.x, 0.0f, to.z) + glm::vec3(1e-4f, 0.0f, 0.0f)) * std::max(m_size * 0.6f, 20.0f);
            Steer(world, glm::vec3(on.x, m_position.y, on.z), m_speed * 0.55f, dt);
        }
        else
        {
            m_velocity *= std::max(1.0f - dt * 1.5f, 0.0f);
            m_position += m_velocity * dt;
        }
        m_lookAt = m_targetAt + glm::vec3(0.0f, 1.0f, 0.0f);
        if (target != nullptr)
        {
            Enter(Mode::Approach, time, "coming to look at what it has found");
            m_call = true;
        }
        else if (time - m_modeSince > 8.0f)
        {
            Enter(Mode::Roam, time, "going about");
        }
        break;
    }
    case Mode::Approach:
    {
        if (target == nullptr)
        {
            Enter(Mode::Linger, time, "looking for where it went");
            break;
        }
        m_targetAt = seenNow ? target->feet : m_targetAt;
        m_lookAt = m_targetAt + glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 goal = m_kind == GiantKind::Swimmer ? m_targetAt + glm::vec3(0.0f, 2.0f, 0.0f) : m_targetAt;
        // Near, a strider does not walk straight in
        const float apart = Flat(m_position, m_targetAt);
        bool circling = false;
        const bool stung = time - m_lastHurt < 4.0f;
        if (m_kind == GiantKind::Walker && !stung && apart < reachOver * 2.6f && apart > reachOver * 1.2f)
        {
            if (time >= m_circleUntil)
            {
                m_circleSide = (static_cast<uint32_t>(time * 7.0f) + m_seed) % 3u == 0u ? m_circleSide : -m_circleSide;
                m_circleUntil = time + 5.0f + static_cast<float>(m_seed % 5u);
            }
            const glm::vec3 from = glm::normalize(glm::vec3(m_position.x - m_targetAt.x, 0.0f, m_position.z - m_targetAt.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
            const glm::vec3 round = glm::angleAxis(0.75f * m_circleSide, glm::vec3(0.0f, 1.0f, 0.0f)) * from;
            const glm::vec3 slant = m_targetAt + round * (apart * 0.75f);
            // Only round open ground
            const glm::vec3 halfway = (m_position + slant) * 0.5f;
            circling = !world.builtUp || (world.builtUp(slant.x, slant.z) <= 0.0f && world.builtUp(halfway.x, halfway.z) <= 0.0f);
            if (circling)
            {
                Steer(world, slant, m_speed * 1.5f, dt, &m_targetAt);
                m_goal = "coming round it, closing in";
            }
        }
        if (!circling)
        {
            Steer(world, goal, m_speed * (m_kind == GiantKind::Walker ? (stung ? 2.1f : 1.7f) : 1.4f), dt);
        }
        // A leviathan not up to them first
        if (Flat(m_kind == GiantKind::Walker ? m_position : m_head, m_targetAt) < (m_kind == GiantKind::Walker ? reachOver * 1.6f : 45.0f))
        {
            Enter(Mode::Hunt, time, "over it, sizing it up");
            m_huntUntil = time + (m_kind == GiantKind::Walker ? 3.0f : 5.0f) * (1.0f - 0.6f * m_annoyed);
        }
        break;
    }
    case Mode::Hunt:
    {
        if (target == nullptr)
        {
            Enter(Mode::Linger, time, "looking for where it went");
            break;
        }
        m_targetAt = seenNow ? target->feet : m_targetAt;
        m_lookAt = m_targetAt + glm::vec3(0.0f, 0.8f, 0.0f);
        // A leviathan goes for nobody it cannot reach
        if (m_kind == GiantKind::Swimmer && world.water && world.ground && !target->inWater)
        {
            const float r = m_radius.empty() ? 2.0f : m_radius.front();
            // As high over the water as its jaws reach at the top of its rush
            const float rears = std::max(5.0f, r * 1.2f + 2.0f) - r * 0.35f - 0.9f - 0.6f;
            bool reaches = false;
            float under = -1.0e9f;
            for (const glm::vec2 off : {glm::vec2(0.0f), glm::vec2(4.0f, 0.0f), glm::vec2(-4.0f, 0.0f), glm::vec2(0.0f, 4.0f), glm::vec2(0.0f, -4.0f)})
            {
                const float x = target->feet.x + off.x;
                const float z = target->feet.z + off.y;
                float surface = 0.0f;
                if (world.water(glm::vec3(x, world.ground(x, z) + 0.5f, z), surface) > 1.5f)
                {
                    under = std::max(under, surface);
                    reaches = reaches || target->feet.y < surface + rears;
                }
            }
            if (!reaches)
            {
                if (under > -1.0e8f)
                {
                    const float round = time * 0.18f + static_cast<float>(m_seed % 628u) * 0.01f;
                    const float wide = std::max(14.0f, m_size * 0.25f);
                    Steer(world, glm::vec3(m_targetAt.x + std::cos(round) * wide, under - r - 1.0f, m_targetAt.z + std::sin(round) * wide), m_speed * 0.7f, dt);
                    m_goal = "under them, out of its reach: waiting for them to come down";
                }
                else
                {
                    Enter(Mode::Linger, time, "they are out of the water, away from it");
                }
                break;
            }
        }
        if (m_kind == GiantKind::Walker)
        {
            if (Flat(m_position, m_targetAt) > reachOver * 0.8f)
            {
                Steer(world, m_targetAt, m_speed * (time - m_lastHurt < 4.0f ? 1.8f : 0.8f), dt, &m_targetAt);
            }
            else
            {
                // Over them it is not still
                const glm::vec3 from = glm::normalize(glm::vec3(m_position.x - m_targetAt.x, 0.0f, m_position.z - m_targetAt.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
                const glm::vec3 round = glm::angleAxis(0.5f * m_circleSide, glm::vec3(0.0f, 1.0f, 0.0f)) * from;
                Steer(world, m_targetAt + round * (reachOver * 0.6f), m_speed * 0.35f, dt, &m_targetAt);
            }
        }
        else
        {
            const float far = std::max(48.0f, m_size * 0.9f);
            const glm::vec3 flatLook = glm::normalize(glm::vec3(target->look.x, 0.0f, target->look.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
            const glm::vec3 fromThem = glm::vec3(m_head.x - m_targetAt.x, 0.0f, m_head.z - m_targetAt.z);
            const float apart = glm::length(fromThem);
            const glm::vec3 outward = apart > 0.5f ? fromThem / apart : -flatLook;
            const float depth = -6.0f;
            const float r = m_radius.empty() ? 2.0f : m_radius.front();
            const bool calm = m_annoyed < 0.3f;
            // Somebody new, and it not hungry yet: by them close, for a look, and gone
            if (!m_looked && m_flankPhase < kIn && calm && m_hunger < 0.8f)
            {
                m_looked = true;
                m_flankPhase = kPass;
                m_flankSince = time;
                m_passWay = -outward;
            }
            // Its own way of coming at them, before its first rush and after every other one
            else if (m_flankPhase < kIn && !m_played && (calm || m_rushes % 2 == 1))
            {
                m_played = true;
                if (m_way == Way::Coiler && apart < std::max(50.0f, m_size * 0.6f))
                {
                    int walls = 0;
                    for (int k = 0; k < 8 && world.builtUp; ++k)
                    {
                        const float a = kTau * static_cast<float>(k) / 8.0f;
                        walls += world.builtUp(m_targetAt.x + std::sin(a) * m_size * 0.25f, m_targetAt.z + std::cos(a) * m_size * 0.25f) > 0.0f ? 1 : 0;
                    }
                    if (walls < 2)
                    {
                        m_flankPhase = kRing;
                        m_flankSince = time;
                        const glm::vec3 heading = Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, -1.0f);
                        m_circleSide = glm::cross(outward, heading).y > 0.0f ? 1.0f : -1.0f;
                    }
                }
                else if (m_way == Way::Riser && world.ground && m_targetAt.y - world.ground(m_targetAt.x, m_targetAt.z) > r * 2.0f + 9.0f)
                {
                    m_flankPhase = kUnder;
                    m_flankSince = time;
                }
            }
            // Already close, or already where they are not looking
            if (m_flankPhase < 2)
            {
                const bool watched = glm::dot(flatLook, outward) > std::cos(glm::radians(55.0f));
                if (apart < far * 0.9f || !watched)
                {
                    m_flankPhase = 2;
                    m_flankSince = time;
                }
            }
            if (m_flankPhase == 0)
            {
                // Away, straight out from them, to well past what can be seen down here
                Steer(world, m_targetAt + outward * (far + 12.0f) + glm::vec3(0.0f, depth, 0.0f), m_speed * 1.3f, dt);
                m_goal = "swimming off into the murk";
                // Until none of it is to be seen from where they are, its tail and all
                if ((m_seenShare <= 0.0f && apart > 40.0f) || apart > far * 1.3f || time - m_flankSince > 16.0f)
                {
                    m_flankPhase = 1;
                    m_flankSince = time;
                }
            }
            else if (m_flankPhase == 1)
            {
                // Round, out there, to behind them
                const glm::vec3 behind = -flatLook;
                const float turn = std::atan2(glm::dot(glm::cross(outward, behind), glm::vec3(0.0f, 1.0f, 0.0f)), glm::dot(outward, behind));
                const float step = std::clamp(turn, -0.6f, 0.6f);
                const glm::vec3 round = glm::angleAxis(step, glm::vec3(0.0f, 1.0f, 0.0f)) * outward;
                // Wider while they can see any of it
                Steer(world, m_targetAt + round * (far + 24.0f * m_seenShare) + glm::vec3(0.0f, depth, 0.0f), m_speed * 1.4f, dt);
                m_goal = m_seenShare > 0.0f ? "going round them, keeping its tail out of their sight" : "going round them, out of sight";
                if ((std::abs(turn) < glm::radians(35.0f) && m_seenShare <= 0.0f) || time - m_flankSince > 18.0f)
                {
                    m_flankPhase = 2;
                    m_flankSince = time;
                }
            }
            else if (m_flankPhase == kPass)
            {
                // Aimed to go by them at a little more than its own thickness, an eye on them all the way
                const glm::vec3 side{-m_passWay.z, 0.0f, m_passWay.x};
                const bool past = glm::dot(fromThem, m_passWay) > 4.0f;
                const glm::vec3 goal = past ? m_targetAt + m_passWay * (far * 1.6f) + side * (r * 2.0f + 6.0f) : m_targetAt + side * (r * 1.4f + 5.0f) + m_passWay * 12.0f;
                Steer(world, goal + glm::vec3(0.0f, past ? depth : 0.0f, 0.0f), m_speed * 1.05f, dt);
                m_goal = "going by them close, looking them over";
                m_huntUntil = std::max(m_huntUntil, time + 1.0f);
                if (!calm)
                {
                    m_flankPhase = kIn;
                    m_flankSince = time;
                }
                else if ((past && apart > far) || time - m_flankSince > 26.0f)
                {
                    m_target = -1;
                    for (auto& [id, aware] : m_aware)
                    {
                        aware = 0.0f;
                    }
                    m_blindUntil = time + 22.0f + static_cast<float>(m_seed % 23u);
                    m_flankPhase = kOff;
                    m_haveRoam = true;
                    m_roamTo = m_position + m_passWay * 90.0f;
                    Enter(Mode::Roam, time, "seen enough of them for now");
                    break;
                }
            }
            else if (m_flankPhase == kRing)
            {
                // Round and round them, its length closing on itself with them in the middle of it
                const float tight = std::max(m_size * 0.21f, r * 4.4f);
                const float ring = glm::mix(tight * 1.5f, tight, glm::smoothstep(0.0f, 8.0f, time - m_flankSince));
                const glm::vec3 next = glm::angleAxis(0.7f * m_circleSide, glm::vec3(0.0f, 1.0f, 0.0f)) * outward;
                Steer(world, m_targetAt + next * ring + glm::vec3(0.0f, 1.0f + 3.0f * std::sin(time * 0.55f), 0.0f), m_speed * 1.7f, dt);
                m_goal = "laying itself round them, closing in";
                const float on = time - m_flankSince;
                const bool behind = glm::dot(flatLook, outward) < -0.3f;
                const bool out = on > 5.0f && apart > ring * 2.0f;
                if (out || (on > 7.0f && behind) || on > 14.0f)
                {
                    m_flankPhase = kIn;
                    m_flankSince = time;
                    if (!out)
                    {
                        m_huntUntil = time;
                        m_nextStrikeAt = std::min(m_nextStrikeAt, time);
                    }
                }
            }
            else if (m_flankPhase == kUnder)
            {
                // Down out of sight to the sea's floor, and along it to under them
                const glm::vec3 under = m_targetAt + target->velocity * 1.2f;
                const float floor = world.ground ? world.ground(under.x, under.z) : m_targetAt.y - 20.0f;
                Steer(world, {under.x, std::max(floor + r + 1.5f, m_targetAt.y - 38.0f), under.z}, m_speed * 1.6f, dt);
                m_goal = "gone down under them";
                if ((Flat(m_head, under) < std::max(6.0f, r * 1.6f) && m_head.y < m_targetAt.y - r - 5.0f) || time - m_flankSince > 12.0f)
                {
                    m_flankPhase = kIn;
                    m_flankSince = time;
                    m_huntUntil = time;
                    m_nextStrikeAt = std::min(m_nextStrikeAt, time);
                }
            }
            else if (m_seenFor > 0.6f && apart > 34.0f && m_brokeOff < 2 && m_annoyed < 0.6f)
            {
                ++m_brokeOff;
                m_flankPhase = kOff;
                m_flankSince = time;
                m_goal = "they are looking at it; off into the murk";
            }
            else if (time < m_runOnUntil)
            {
                // Just past them, missed
                const glm::vec3 heading = Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, -1.0f);
                Steer(world, m_position + heading * 60.0f + glm::vec3(0.0f, m_targetAt.y - 4.0f - m_position.y, 0.0f), m_speed * 1.6f, dt);
                m_goal = "past them, coming round";
                m_huntUntil = std::max(m_huntUntil, m_runOnUntil);
            }
            else
            {
                // In, from behind and a little below, fast and dark
                Steer(world, m_targetAt + glm::vec3(0.0f, -2.0f, 0.0f), m_speed * 2.2f, dt);
                m_goal = "coming in at them from behind, out of the dark";
                if (glm::distance(m_head, m_targetAt) < 26.0f || time - m_flankSince > 12.0f)
                {
                    m_huntUntil = std::min(m_huntUntil, time);
                    m_nextStrikeAt = std::min(m_nextStrikeAt, time);
                }
                else
                {
                    m_huntUntil = std::max(m_huntUntil, time + 0.5f); // Not its rush from out there
                }
            }
            if (m_flankPhase < kIn || m_flankPhase > kIn)
            {
                m_huntUntil = std::max(m_huntUntil, time + 0.5f);
            }
        }
        // A strider reaches only for somebody it can reach
        const bool inReach = m_kind == GiantKind::Swimmer || Flat(m_position, m_targetAt) < reachOver;
        if (time >= m_huntUntil && time >= m_nextStrikeAt && inReach)
        {
            Enter(Mode::Strike, time, m_kind == GiantKind::Swimmer ? "goes for it" : !HasStrands() ? "raising a foot to stamp on it" : "reaching down for it");
            m_strike = 0.0f;
            m_struck = false;
            // Where it reaches
            m_strikeAt = target->feet + target->velocity * 0.6f;
        }
        break;
    }
    case Mode::Strike:
    {
        const float windup = m_kind == GiantKind::Walker ? kStrikeWindup : 1.2f;
        // The leviathan's rush the longer
        const float duration = m_kind == GiantKind::Walker ? kStrikeAll : windup + 2.2f;
        m_strike = std::clamp((time - m_modeSince) / duration, 0.0f, 1.0f);
        // Still gaining on them, a leviathan does not give its rush up
        if (m_kind == GiantKind::Swimmer && m_strike >= 1.0f && target != nullptr && !m_struck && m_rushNearest < 60.0f && time - m_passedAt < 0.4f && time - m_modeSince < duration + 3.0f)
        {
            m_strike = 0.98f;
        }
        m_lookAt = m_strikeAt + glm::vec3(0.0f, 0.5f, 0.0f);
        if (m_kind == GiantKind::Swimmer)
        {
            const bool rushing = time - m_modeSince > windup;
            if (target != nullptr && rushing)
            {
                m_strikeAt = target->feet + glm::vec3(0.0f, 0.9f, 0.0f);
            }
            if (rushing && !m_rushStarted)
            {
                m_rushStarted = true;
                m_rushHeard = true;
            }
            // Never through a building, nor rock
            if (rushing && world.clear && !m_struck && !world.clear(m_head, m_strikeAt))
            {
                m_strike = 1.0f;
            }
            if (target != nullptr && rushing)
            {
                const float closing = std::max(glm::length(m_velocity), 1.0f);
                m_strikeAt += target->velocity * std::min(glm::distance(m_head, m_strikeAt) / closing, 1.5f);
            }
            Steer(world, m_strikeAt, m_speed * (rushing ? 3.2f : 0.8f), dt);
            // Gone by them
            if (rushing && target != nullptr)
            {
                const float near = glm::distance(m_head, target->feet + glm::vec3(0.0f, 0.9f, 0.0f));
                if (near < m_rushNearest)
                {
                    m_rushNearest = near;
                    m_passedAt = time;
                }
                else if (m_rushNearest < std::max(14.0f, m_headLength * 1.2f) && near > m_rushNearest + 4.0f && !m_struck)
                {
                    m_strike = 1.0f;
                }
            }
        }
        else
        {
            m_velocity *= std::max(1.0f - dt * 3.0f, 0.0f);
            m_position += m_velocity * dt;
            // Following them until it is on its way down, and then wherever they were going: turn aside and it misses
            const float left = windup - (time - m_modeSince);
            if (target != nullptr && !target->roofed && left > 0.5f)
            {
                const glm::vec3 wanted = target->feet + target->velocity * 0.5f;
                if (Flat(wanted, m_position) < reachOver * 1.25f)
                {
                    m_strikeAt += (wanted - m_strikeAt) * std::min(dt * 6.0f, 1.0f);
                }
            }
        }
        // A leviathan's jaws can close from halfway into its wind-up
        const float landsAt = (m_kind == GiantKind::Walker ? windup : windup * 0.5f) / duration;
        if (!m_struck && m_strike >= landsAt)
        {
            m_struck = true;
            const glm::vec3 reachedTo = m_kind == GiantKind::Walker ? m_strikeAt : m_holdWanted;
            // A leviathan's reach as wide as its jaws
            const float radius = m_kind == GiantKind::Walker ? (!HasStrands() ? 3.2f : 1.35f) : std::max(5.0f, (m_radius.empty() ? 2.0f : m_radius.front()) * 1.2f + 2.0f);
            const GiantSensed* caught = nullptr;
            float nearest = radius;
            for (const GiantSensed& who : people)
            {
                if (!who.alive || who.roofed)
                {
                    continue;
                }
                const float off = m_kind == GiantKind::Walker ? Flat(who.feet, reachedTo) : glm::distance(who.feet + glm::vec3(0.0f, 0.9f, 0.0f), reachedTo);
                // Nothing solid between
                const glm::vec3 chest = who.feet + glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 from = m_kind == GiantKind::Walker ? chest + glm::vec3(0.0f, 6.0f, 0.0f) : m_head;
                if (off < nearest && (!world.clear || world.clear(from, chest)))
                {
                    nearest = off;
                    caught = &who;
                }
            }
            if (caught == nullptr && m_kind == GiantKind::Swimmer && m_strike < 1.0f)
            {
                m_struck = false;
            }
            if (caught != nullptr)
            {
                // Taken up -- the strider's into its hand or its jaws, to be looked at
                if (m_kind == GiantKind::Walker && HasStrands())
                {
                    TakeHold(*caught, time);
                }
                else
                {
                    Blow blow;
                    blow.player = caught->id;
                    blow.at = reachedTo;
                    // A leviathan's bite never enough by itself
                    blow.damage = m_kind == GiantKind::Swimmer ? 24.0f + 10.0f * m_annoyed + 6.0f * (1.0f - nearest / radius)
                                                               : 30.0f + 25.0f * m_annoyed + 15.0f * (1.0f - nearest / radius);
                    // A strider's foot stamped down on them
                    if (m_kind == GiantKind::Walker && m_footfalls.size() < 16)
                    {
                        m_footfalls.push_back(reachedTo);
                    }
                    const glm::vec3 away = caught->feet - reachedTo;
                    blow.push = (glm::length(away) > 0.1f ? glm::normalize(away) : Yawed(m_yaw) * glm::vec3(0.0f, 0.0f, -1.0f)) * 9.0f + glm::vec3(0.0f, 3.0f, 0.0f);
                    m_blows.push_back(blow);
                }
            }
        }
        // Missed them, and then found them, feeling about
        else if (m_struck && m_kind == GiantKind::Walker && HasStrands() && m_strike < 1.0f)
        {
            const GiantSensed* found = Touched(world, people, StrandTip(), 0.95f);
            if (found != nullptr && !found->roofed)
            {
                TakeHold(*found, time);
            }
        }
        if (m_strike >= 1.0f && m_mode == Mode::Strike)
        {
            // A leviathan's rush that never came near them
            if (m_kind == GiantKind::Swimmer && target != nullptr && !target->roofed)
            {
                const float nearEnough = std::max(9.0f, (m_radius.empty() ? 2.0f : m_radius.front()) * 2.0f);
                m_rushFails = m_rushNearest > nearEnough ? m_rushFails + 1 : 0;
                if (m_rushFails >= 2)
                {
                    m_rushFails = 0;
                    m_giveUpAt = target->feet;
                    m_giveUpUntil = time + 90.0f;
                }
            }
            m_rushStarted = false;
            m_strike = 0.0f;
            ++m_rushes;
            m_played = false;
            m_brokeOff = 0;
            m_flankPhase = 1;
            m_flankSince = time;
            m_rushNearest = 1.0e9f;
            m_runOnUntil = m_kind == GiantKind::Swimmer ? time + 2.2f : -1.0f;
            // A leviathan missed comes round again soon
            m_nextStrikeAt = time + (m_kind == GiantKind::Swimmer ? glm::mix(2.5f, 1.0f, m_annoyed) : glm::mix(5.0f, 2.0f, m_annoyed));
            if (target != nullptr && target->roofed)
            {
                m_nextStrikeAt = time + 9.0f; // At the way in they went by, now and then
            }
            const bool stillIn = target != nullptr && target->roofed;
            Enter(target != nullptr && !stillIn ? Mode::Hunt : Mode::Linger, time,
                  stillIn ? "waiting about where they went in" : target != nullptr ? "missed; after it again" : "looking for where it went");
            m_huntUntil = time + (m_kind == GiantKind::Swimmer ? 1.5f : glm::mix(4.0f, 1.0f, m_annoyed));
        }
        break;
    }
    case Mode::Hold:
    {
        // Whoever it holds is dead
        if (held == nullptr || !held->alive)
        {
            Blow blow;
            blow.player = m_holding;
            blow.release = true;
            m_blows.push_back(blow);
            m_holding = -1;
            m_lowering = false;
            m_hunger = 0.0f;
            m_nextStrikeAt = time + 10.0f;
            Enter(target != nullptr ? Mode::Hunt : Mode::Roam, time, "finished with what it held");
            break;
        }
        m_strike = 0.0f;
        const float heldFor = time - m_holdSince;
        if (m_kind == GiantKind::Walker)
        {
            // Lifted to its eyes and turned over, looked at
            m_velocity *= std::max(1.0f - dt * 2.0f, 0.0f);
            m_position += m_velocity * dt;
            m_lookAt = m_holdPoint;
            if (m_heldBack > 1.2f)
            {
                Drop(time, "could not get it out");
                break;
            }
            if (heldFor < 2.5f)
            {
                m_goal = "has it; lifting it up to look at";
                break;
            }
            if (heldFor < 5.0f)
            {
                m_goal = "turning it over in front of its eyes";
                break;
            }
            // It does something with them
            if (!m_eats && !m_lowering && heldFor < 5.0f + dt * 1.5f)
            {
                m_eats = m_hunger > 0.5f || m_annoyed > 0.45f || m_slams > 0;
            }
            if (m_eats)
            {
                m_goal = m_annoyed > 0.45f ? "angry: eating what it holds" : "hungry: eating what it holds";
                // Two bites and it has had enough of them, unless it is past all patience
                if (time >= m_nextBiteAt && m_bites >= 2 && m_annoyed < 0.9f)
                {
                    m_eats = false;
                    m_lowering = true;
                    m_throwSince = time;
                }
                else if (time >= m_nextBiteAt)
                {
                    ++m_bites;
                    Blow bite;
                    bite.player = m_holding;
                    bite.damage = 24.0f + 10.0f * m_annoyed;
                    bite.at = m_holdPoint;
                    m_blows.push_back(bite);
                    m_nextBiteAt = time + 1.4f;
                }
                break;
            }
            // Thrown: drawn back and up beside it, then swung round and flung away
            if (!m_lowering)
            {
                m_lowering = true;
                m_throwSince = time;
            }
            const float swung = time - m_throwSince;
            if (swung < kThrowWindup)
            {
                m_goal = "drawing it back to throw it";
                break;
            }
            // Swung through first
            if (swung < kThrowWindup + 0.35f || (glm::distance(m_holdPoint, m_holdWanted) > 2.5f && swung < kThrowWindup + 1.6f))
            {
                m_goal = "throwing it";
                break;
            }
            Blow blow;
            blow.player = m_holding;
            blow.at = m_holdPoint;
            blow.damage = 10.0f;
            blow.push = Yawed(m_yaw - 0.35f) * glm::vec3(0.0f, 0.0f, -1.0f) * 13.0f + glm::vec3(0.0f, 3.0f, 0.0f);
            blow.release = true;
            m_blows.push_back(blow);
            ++m_slams;
            m_holding = -1;
            m_lowering = false;
            m_throwSince = -1.0f;
            m_nextStrikeAt = time + 3.0f;
            Enter(Mode::Hunt, time, "threw it away; coming for it again");
            m_huntUntil = time + 1.5f;
            break;
        }
        // A leviathan holds nobody
        Drop(time, "it does not hold anybody");
        break;
    }
    case Mode::Linger:
    {
        // Round to a window by them, where there is one
        glm::vec3 pane{0.0f};
        glm::vec3 paneOut{0.0f, 0.0f, 1.0f};
        const bool byWindow = m_kind == GiantKind::Walker && HasStrands() && target != nullptr && target->roofed && world.window &&
                              world.window(target->feet + glm::vec3(0.0f, 1.0f, 0.0f), pane, paneOut) && Flat(m_position, pane) < m_bodyHeight * 2.5f;
        if (byWindow)
        {
            m_targetAt = {pane.x + paneOut.x * 1.5f, m_targetAt.y, pane.z + paneOut.z * 1.5f};
        }
        m_lookAt = m_targetAt + glm::vec3(0.0f, 2.0f, 0.0f);
        if (m_searches)
        {
            // Along the wall and the windows of where they went in
            const glm::vec3 to = glm::normalize(glm::vec3(m_targetAt.x - m_position.x, 0.0f, m_targetAt.z - m_position.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
            m_lookAt += glm::vec3(-to.z, 0.0f, to.x) * (9.0f * std::sin(time * 0.45f)) + glm::vec3(0.0f, 1.2f * std::sin(time * 0.9f), 0.0f);
        }
        if (m_kind == GiantKind::Swimmer)
        {
            // Gone up out of the water
            if (Flat(m_lingerSpot, m_targetAt) < 30.0f)
            {
                const glm::vec3 away = glm::normalize(glm::vec3(m_position.x - m_targetAt.x, 0.0f, m_position.z - m_targetAt.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
                m_lingerSpot = m_targetAt + away * std::max(70.0f, m_size * 1.8f) + glm::vec3(0.0f, -12.0f, 0.0f);
            }
            if (m_windowPass > 0)
            {
                // Below
            }
            else if (Flat(m_position, m_lingerSpot) > 12.0f)
            {
                Steer(world, m_lingerSpot, m_speed * 0.5f, dt);
            }
            else
            {
                m_velocity *= std::max(1.0f - dt * 0.6f, 0.0f);
                m_position += m_velocity * dt;
            }
            m_goal = "drawn off, waiting in the murk";
            m_lookAt = m_position + Yawed(m_yaw) * glm::vec3(0.0f, -4.0f, -60.0f);
            // By a window they can be seen through, now and then, looking in
            const glm::vec3 chest = m_targetAt + glm::vec3(0.0f, 1.0f, 0.0f);
            if (m_windowPass == 0 && target != nullptr && target->roofed && world.seaWindow && time > std::max(m_nextWindowAt, m_waitSince + 6.0f))
            {
                m_nextWindowAt = time + 4.0f;
                if (world.seaWindow(chest, pane, paneOut))
                {
                    const float off = (m_radius.empty() ? 2.0f : m_radius.front()) * 1.5f + 7.0f;
                    const glm::vec3 alongWall = glm::normalize(glm::cross(paneOut, glm::vec3(0.0f, 1.0f, 0.0f))) * (glm::dot(glm::cross(paneOut, glm::vec3(0.0f, 1.0f, 0.0f)), m_position - pane) > 0.0f ? 1.0f : -1.0f);
                    const float reachOut = std::max(m_size * 0.55f, 26.0f);
                    m_passFrom = pane + paneOut * (off + 9.0f) + alongWall * reachOut;
                    m_passTo = pane + paneOut * (off + 9.0f) - alongWall * reachOut;
                    m_passWay = pane + paneOut * off;
                    m_windowPass = 1;
                    m_flankSince = time;
                }
            }
            if (m_windowPass > 0)
            {
                const glm::vec3 to = m_windowPass == 1 ? m_passFrom : m_windowPass == 2 ? m_passWay : m_passTo;
                Steer(world, to, m_speed * (m_windowPass == 1 ? 1.1f : 0.6f), dt);
                m_goal = m_windowPass == 1 ? "coming round to a window" : "going by the window, looking in at them";
                m_lookAt = chest;
                if (glm::distance(m_head, to) < std::max(8.0f, m_size * 0.12f) || time - m_flankSince > 30.0f)
                {
                    m_windowPass = m_windowPass < 3 ? m_windowPass + 1 : 0;
                    m_flankSince = time;
                    m_nextWindowAt = time + 45.0f + static_cast<float>(m_seed % 40u);
                }
            }
        }
        else if (!HasStrands() && Flat(m_position, m_targetAt) < m_bodyHeight * 1.2f)
        {
            // With nothing to reach in with, it does not stamp at the building
            if (time >= m_nextStrikeAt || Flat(m_lingerSpot, m_targetAt) > m_bodyHeight * 1.5f)
            {
                const glm::vec3 from = glm::normalize(glm::vec3(m_position.x - m_targetAt.x, 0.0f, m_position.z - m_targetAt.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
                const float swing = (((m_seed + static_cast<uint32_t>(time)) & 1u) != 0u ? 1.0f : -1.0f) * 0.7f;
                m_lingerSpot = m_targetAt + glm::angleAxis(swing, glm::vec3(0.0f, 1.0f, 0.0f)) * from * (m_bodyHeight * 0.75f);
                m_nextStrikeAt = time + 7.0f;
            }
            if (Flat(m_position, m_lingerSpot) > m_bodyHeight * 0.15f)
            {
                Steer(world, m_lingerSpot, m_speed * 0.35f, dt);
            }
            else
            {
                m_velocity *= std::max(1.0f - dt, 0.0f);
                m_position += m_velocity * dt;
            }
        }
        else if (Flat(m_position, m_targetAt) > m_bodyHeight * 0.5f)
        {
            Steer(world, m_targetAt, m_speed, dt);
        }
        else
        {
            m_velocity *= std::max(1.0f - dt, 0.0f);
            m_position += m_velocity * dt;
            // Waiting on them where they went in, it does not only wait
            if (HasStrands() && time >= m_nextStrikeAt && time - m_modeSince > 4.0f && target != nullptr && target->roofed)
            {
                const glm::vec3 door = m_targetAt + glm::vec3(0.0f, 1.2f, 0.0f);
                m_reachingIn = false;
                m_reachDoor = m_targetAt;
                // By whichever doorway stands open there, the one nearest the way they went
                if (Flat(target->feet, m_targetAt) < 16.0f && std::abs(target->feet.y - m_targetAt.y) < 2.5f && world.roofed)
                {
                    const glm::vec3 went = glm::normalize(glm::vec3(target->feet.x - m_targetAt.x, 0.0f, target->feet.z - m_targetAt.z) + glm::vec3(1e-4f, 0.0f, 0.0f));
                    float best = -2.0f;
                    for (int k = 0; k < 16; ++k)
                    {
                        const glm::vec3 way = Yawed(glm::two_pi<float>() * static_cast<float>(k) / 16.0f) * went;
                        for (float off = 0.0f; off < 6.0f && glm::dot(way, went) > best; off += 0.5f)
                        {
                            const glm::vec3 in = door + way * (off + 1.5f);
                            if (world.roofed(door + way * off) && world.roofed(in))
                            {
                                if (!world.clear || world.clear(door, in))
                                {
                                    best = glm::dot(way, went);
                                    m_reachingIn = true;
                                    m_reachDoor = m_targetAt + way * off;
                                }
                                break;
                            }
                        }
                    }
                }
                if (byWindow)
                {
                    m_reachingIn = true;
                    m_atWindow = true;
                    m_windowAt = pane;
                    m_windowOut = paneOut;
                    m_reachDoor = pane - glm::vec3(0.0f, 1.25f, 0.0f);
                }
                m_nextStrikeAt = time + 6.0f;
                if (m_reachingIn)
                {
                    m_strikeAt = m_reachDoor + glm::vec3(0.0f, 1.25f, 0.0f);
                    m_strike = 0.0f;
                    m_holder = -1;
                    m_feelTrail.clear();
                    m_feelRolls = m_seed * 40503u + static_cast<uint32_t>(time * 13.0f);
                    m_feelNext = 0.0f;
                    m_feelSpeed = 0.0f;
                    Enter(Mode::Feel, time, byWindow ? "reaching in through a window, feeling about for it" : "reaching in after it, feeling about for it");
                }
            }
        }
        const bool back = target != nullptr && !target->roofed && (m_kind == GiantKind::Walker || target->inWater) && seenNow && !givenUp;
        if (back)
        {
            Enter(Mode::Approach, time, "there it is again");
        }
        else if (!givenUp && time - m_waitSince > (m_kind == GiantKind::Swimmer ? 10.0f : 20.0f))
        {
            // Not for good
            if (m_kind == GiantKind::Walker && m_comeBackAt < 0.0f)
            {
                m_comeBackTo = m_targetAt;
                m_comeBackAt = time + 60.0f + static_cast<float>((m_seed * 2654435761u) >> 26);
            }
            m_target = -1;
            for (auto& entry : m_aware)
            {
                entry.second = 0.0f;
            }
            Enter(Mode::Roam, time, "lost interest");
            m_haveRoam = false;
        }
        break;
    }
    case Mode::Feel:
    {
        m_velocity *= std::max(1.0f - dt * 2.0f, 0.0f);
        m_position += m_velocity * dt;
        m_lookAt = m_reachDoor + glm::vec3(0.0f, 1.0f, 0.0f);
        const bool still = FeelAbout(world, target, time, dt);
        // Only what the tip itself has come to
        const GiantSensed* found = time - m_modeSince > 1.6f && glm::distance(StrandTip(), m_strikeAt) < 1.5f ? Touched(world, people, StrandTip(), 0.7f) : nullptr;
        if (found != nullptr)
        {
            TakeHold(*found, time);
        }
        else if (!still)
        {
            m_nextStrikeAt = time + 7.0f;
            Enter(Mode::Linger, time, "found nothing in there; waiting about where they went in");
        }
        break;
    }
    case Mode::Dead:
    case Mode::Count:
        break;
    }
    m_shownAt = m_position;
    m_shownYaw = m_yaw;
}

void Giant::Force(Mode mode, int target, const glm::vec3& at, float time)
{
    if (m_mode == Mode::Dead || m_mode == Mode::Hold)
    {
        return;
    }
    m_target = target;
    m_targetAt = at;
    m_lastSeen = time;
    m_frozen = false;
    m_huntUntil = time;
    m_nextStrikeAt = time;
    m_flankPhase = 0;
    if (mode == Mode::Strike)
    {
        m_strike = 0.0f;
        m_struck = false;
        m_strikeAt = at;
    }
    if (mode == Mode::Hunt)
    {
        m_huntUntil = time + 3.0f;
    }
    Enter(mode, time, "made to (giant_do)");
    m_modeSince = time;
}

glm::vec3 Giant::HeadForward() const
{
    if (m_kind == GiantKind::Swimmer && m_spineAt.size() >= 2)
    {
        return glm::normalize(m_spineAt[0] - m_spineAt[1] + glm::vec3(1e-5f));
    }
    return {-std::sin(m_yaw), 0.0f, -std::cos(m_yaw)};
}

glm::vec3 Giant::OutOfBody(const glm::vec3& point, float pad) const
{
    glm::vec3 out{0.0f};
    if (m_kind != GiantKind::Swimmer || m_mode == Mode::Dead)
    {
        return out;
    }
    for (size_t k = 0; k + 1 < m_spineAt.size() && k + 1 < m_radius.size(); ++k)
    {
        const glm::vec3 a = m_spineAt[k];
        const glm::vec3 b = m_spineAt[k + 1];
        const glm::vec3 ab = b - a;
        const float u = std::clamp(glm::dot(point - a, ab) / std::max(glm::dot(ab, ab), 1e-4f), 0.0f, 1.0f);
        const glm::vec3 nearest = a + ab * u;
        const float r = glm::mix(m_radius[k], m_radius[k + 1], u) * 0.9f + pad;
        const glm::vec3 away = point - nearest;
        const float d = glm::length(away);
        if (d < r)
        {
            const glm::vec3 push = (d > 1e-3f ? away / d : glm::vec3(0.0f, 1.0f, 0.0f)) * (r - d);
            if (glm::length(push) > glm::length(out))
            {
                out = push;
            }
        }
    }
    return out;
}

void Giant::TakeHold(const GiantSensed& who, float time)
{
    Blow blow;
    blow.player = who.id;
    blow.at = who.feet + glm::vec3(0.0f, 1.0f, 0.0f);
    blow.grab = true;
    m_blows.push_back(blow);
    m_holding = who.id;
    m_holdSince = time;
    m_hurtHolding = 0.0f;
    m_holdPoint = who.feet + glm::vec3(0.0f, 0.3f, 0.0f);
    m_heldBack = 0.0f;
    m_pullOutUntil = who.roofed ? time + 1.6f : -1.0f;
    m_reachInside = who.feet;
    m_nextBiteAt = time + 1.2f;
    m_bites = 0;
    m_eats = false;
    m_lowering = false;
    Enter(Mode::Hold, time, "has it; lifting it up to look at");
}

void Giant::Drop(float time, const char* why)
{
    if (m_holding < 0)
    {
        return;
    }
    m_holding = -1;
    m_lowering = false;
    if (m_mode == Mode::Dead)
    {
        return;
    }
    m_mode = Mode::Hunt;
    m_modeSince = time;
    m_huntUntil = time + 3.0f;
    m_nextStrikeAt = time + 5.0f;
    m_goal = why;
}

void Giant::TakeDamage(float amount, int byPlayer, float time, BodyHandle hit)
{
    if (m_mode == Mode::Dead)
    {
        return;
    }
    // In the head, most
    for (const BoneBox& box : m_boxes)
    {
        if (box.head && hit.IsValid() && box.body == hit)
        {
            amount *= 2.5f;
        }
    }
    m_health = std::max(m_health - amount, 0.0f);
    if (m_health <= 0.0f)
    {
        // Killed: it lets go of anybody it had, and falls
        if (m_holding >= 0)
        {
            Blow blow;
            blow.player = m_holding;
            blow.release = true;
            m_blows.push_back(blow);
            m_holding = -1;
        }
        m_mode = Mode::Dead;
        m_modeSince = time;
        m_deadSince = time;
        m_goal = "dead";
        m_call = true;
        return;
    }
    // Felt, not feared
    m_annoyed = std::min(std::max(m_annoyed, 0.35f) + amount / 250.0f, 1.0f);
    m_lastHurt = time;
    // Shot while it looks them over, it strikes
    if (m_mode == Mode::Hunt)
    {
        m_huntUntil = std::min(m_huntUntil, time + 0.4f);
        m_nextStrikeAt = std::min(m_nextStrikeAt, time + 0.8f);
    }
    if (m_kind == GiantKind::Swimmer)
    {
        m_looked = true;
        m_blindUntil = -1.0f;
        m_signal = m_signal == kLying ? 0 : m_signal;
        m_hurtLately += amount;
        if (m_hurtLately > m_maxHealth * 0.16f)
        {
            // Enough for now
            m_hurtLately = 0.0f;
            m_fleeUntil = time + 20.0f + static_cast<float>(m_seed % 11u);
            m_fleeFrom = m_targetAt;
        }
    }
    if (m_holding >= 0)
    {
        m_hurtHolding += amount;
        if (m_hurtHolding > std::max(260.0f, m_maxHealth * 0.06f))
        {
            Blow blow;
            blow.player = m_holding;
            blow.release = true;
            m_blows.push_back(blow);
            Drop(time, "shot until it let go");
        }
    }
    auto found = std::find_if(m_aware.begin(), m_aware.end(), [&](const auto& a) { return a.first == byPlayer; });
    if (found == m_aware.end())
    {
        m_aware.push_back({byPlayer, 1.0f});
    }
    else
    {
        found->second = std::max(found->second, 1.0f);
    }
    if (byPlayer >= 0 && (m_target < 0 || m_holding < 0))
    {
        m_target = byPlayer;
        m_lastSeen = time;
    }
    // Shot, it comes for whoever shot it, at once, wherever it was looking
    if (m_mode == Mode::Roam || m_mode == Mode::Notice || m_mode == Mode::Linger)
    {
        m_frozen = false;
        m_mode = Mode::Approach;
        m_modeSince = time;
        m_goal = "shot: coming for whoever did it";
        m_call = true;
    }
}

bool Giant::Owns(BodyHandle body) const
{
    return m_limp.BoneOf(body) >= 0 || std::any_of(m_boxes.begin(), m_boxes.end(), [&](const BoneBox& box) { return box.body == body || (box.solid.IsValid() && box.solid == body); });
}

int Giant::PartOf(BodyHandle body) const
{
    const int limp = m_limp.BoneOf(body);
    const auto found = std::find_if(m_boxes.begin(), m_boxes.end(), [&](const BoneBox& box) { return box.body == body || (box.solid.IsValid() && box.solid == body) || (limp >= 0 && box.bone == limp); });
    return body.IsValid() && found != m_boxes.end() ? static_cast<int>(found - m_boxes.begin()) : -1;
}

BodyHandle Giant::Part(int part) const
{
    return part >= 0 && part < static_cast<int>(m_boxes.size()) ? m_boxes[static_cast<size_t>(part)].body : BodyHandle{};
}

Giant::Beam Giant::Searchlight(size_t lamp) const
{
    Beam beam;
    if (lamp < m_lamps.size())
    {
        beam.from = m_lamps[lamp].at;
        beam.way = m_lamps[lamp].way;
        beam.colour = m_beamColour;
        beam.strength = m_lamps[lamp].on * m_lamps[lamp].flicker;
    }
    return beam;
}

bool Giant::InBeam(const glm::vec3& at) const
{
    for (size_t k = 0; k < m_lamps.size(); ++k)
    {
        const Beam beam = Searchlight(k);
        const glm::vec3 to = at - beam.from;
        const float away = glm::length(to);
        if (beam.strength > 0.5f && away > 1.0f && away < kBeamReach && glm::dot(to / away, beam.way) > std::cos(glm::radians(kBeamAngle)))
        {
            return true;
        }
    }
    return false;
}

namespace
{
// How lit its lights are, so long into saying something (1 to 5 flashes, or 6 its call). Below nought once it has been said
float SignalLit(int signal, float t)
{
    constexpr float kDark = 0.9f; // out first
    constexpr float kLit = 0.34f;
    constexpr float kOut = 0.3f;
    if (signal <= 0 || t < 0.0f)
    {
        return -1.0f;
    }
    t -= kDark;
    if (t < 0.0f)
    {
        return 0.0f;
    }
    if (signal >= 6)
    {
        return t < 1.1f || (t > 1.5f && t < 1.85f) || (t > 2.25f && t < 3.35f) ? 1.0f : t < 4.2f ? 0.0f : -1.0f;
    }
    if (t > static_cast<float>(signal) * (kLit + kOut) + 0.7f)
    {
        return -1.0f;
    }
    return t < static_cast<float>(signal) * (kLit + kOut) && std::fmod(t, kLit + kOut) < kLit ? 1.0f : 0.0f;
}
} // namespace

void Giant::MoveLamps(const GiantWorld& world, float time, float dt)
{
    const bool found = m_mode == Mode::Approach || m_mode == Mode::Hunt || m_mode == Mode::Strike;
    const float clock = m_swayClock >= 0.0f ? m_swayClock : time;
    const float said = SignalLit(m_signal, time - m_signalSince);
    const bool saying = said >= 0.0f && m_mode != Mode::Dead;
    // Cold going about, warming as it notices something, red on them, green when it is saying something
    const glm::vec3 colour = saying ? glm::vec3(0.5f, 1.0f, 0.78f)
                             : m_mode == Mode::Notice || m_mode == Mode::Approach || m_mode == Mode::Linger ? glm::vec3(1.0f, 0.74f, 0.36f)
                             : m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold || m_mode == Mode::Feel ? glm::vec3(1.0f, 0.27f, 0.13f)
                                                                                                                            : glm::vec3(0.86f, 0.94f, 1.0f);
    m_beamColour += (colour - m_beamColour) * std::min(dt * (saying ? 9.0f : 1.6f), 1.0f);
    for (size_t k = 0; k < m_lamps.size(); ++k)
    {
        Lamp& lamp = m_lamps[k];
        if (m_mode == Mode::Dead)
        {
            // Out in a flicker, and still
            lamp.on = std::max(lamp.on - dt * 2.8f, 0.0f);
            lamp.flicker = lamp.on > 0.0f && std::sin(clock * 53.0f) + std::sin(clock * 31.0f + 2.0f) > 0.1f ? 1.0f : 0.15f;
            lamp.lidSpeed.fill(0.0f);
            continue;
        }
        const float n = static_cast<float>(k);
        glm::vec3 at = m_lookAt;
        if (k > 0 && !saying)
        {
            const float side = k == 1 ? 1.0f : -1.0f;
            if (m_mode == Mode::Roam || m_mode == Mode::Notice)
            {
                // Its own ground to go over
                const glm::vec3 off = Yawed(side * (0.95f + 0.55f * std::sin(clock * 0.23f + n * 2.0f))) * (m_lookAt - m_position);
                at = m_position + off * (0.85f + 0.4f * std::sin(clock * (0.13f + 0.05f * n) + n));
            }
            else
            {
                // Round them, closing in as it does
                const float wide = m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold ? 2.6f : 8.0f;
                const float a = side * clock * 0.7f + n * 2.4f;
                at += glm::vec3(std::cos(a), 0.0f, std::sin(a)) * wide;
            }
            at.y = world.ground ? std::max(world.ground(at.x, at.z), m_lookAt.y - 6.0f) : at.y;
        }
        lamp.aim = lamp.aimed ? lamp.aim + (at - lamp.aim) * std::min(dt * (found || saying ? 3.5f : 1.6f), 1.0f) : at;
        lamp.aimed = true;
        const float wanted = saying ? said : LampWanted(clock + n * 7.0f) ? 1.0f : 0.0f;
        // Peeled open flap by flap and shut again, quick as blinking when it is saying something
        const float rate = dt * (saying ? 12.0f : wanted > 0.5f ? 0.9f : 1.7f);
        lamp.open = std::clamp(lamp.open + std::clamp(wanted - lamp.open, -rate, rate), 0.0f, 1.0f);
        float least = 1.0f;
        for (size_t i = 0; i < kLids; ++i)
        {
            const float order = static_cast<float>((i * 2u + m_seed) % kLids) / static_cast<float>(kLids);
            // Never quite still
            const float twitch = std::pow(std::max(std::sin(clock * (1.3f + 0.31f * order) + 5.0f * order + n), 0.0f), 24.0f);
            const float to = glm::smoothstep(0.42f * order, 0.42f * order + 0.58f, lamp.open) + 0.09f * twitch + 0.018f * std::sin(clock * 5.0f + 9.0f * order);
            const float stiff = saying ? 900.0f : 150.0f;
            const float damp = saying ? 42.0f : 13.0f;
            for (int pass = 0; pass < 4; ++pass)
            {
                lamp.lidSpeed[i] += ((to - lamp.lid[i]) * stiff - lamp.lidSpeed[i] * damp) * std::min(dt, 0.05f) * 0.25f;
                lamp.lid[i] = std::clamp(lamp.lid[i] + lamp.lidSpeed[i] * std::min(dt, 0.05f) * 0.25f, -0.05f, 1.25f);
            }
            least = std::min(least, lamp.lid[i]);
        }
        const float lit = glm::smoothstep(saying ? 0.1f : 0.25f, 0.8f, least);
        lamp.on += (lit - lamp.on) * std::min(dt * (saying ? 40.0f : 9.0f), 1.0f);
        // Catching as it is lit
        const bool catching = !saying && wanted > 0.5f && lamp.on > 0.02f && lamp.on < 0.9f;
        lamp.flicker = catching && std::sin(clock * 47.0f + n) + std::sin(clock * 71.0f) < 0.4f ? 0.2f : 1.0f;
    }
}

bool Giant::Talk(const GiantWorld& world, const std::vector<GiantSensed>& people, float time, float dt)
{
    const bool busy = m_mode == Mode::Hunt || m_mode == Mode::Strike || m_mode == Mode::Hold || m_mode == Mode::Feel || m_mode == Mode::Dead;
    const bool hurt = m_lastHurt > 0.0f && time - m_lastHurt < 60.0f;
    if (m_lamps.empty() || busy || hurt)
    {
        m_talkTo = -1;
        m_calmUntil = -1.0f;
        m_flashes.clear();
        return false;
    }
    if (m_talkTo >= 0 && time > m_talkUntil)
    {
        m_talkTo = -1;
        m_talked = 0;
        m_askedFor = 0;
    }
    const GiantSensed* with = nullptr;
    const GiantSensed* nearest = nullptr;
    for (const GiantSensed& who : people)
    {
        auto seen = std::find_if(m_flashes.begin(), m_flashes.end(), [&](const Flashes& f) { return f.id == who.id; });
        if (seen == m_flashes.end())
        {
            m_flashes.push_back({who.id, who.torch, 0, -100.0f});
            seen = m_flashes.end() - 1;
        }
        if (who.torch && !seen->lit)
        {
            seen->count = time - seen->last > 2.5f ? 1 : seen->count + 1;
            seen->last = time;
        }
        seen->lit = who.torch;
        if (who.alive && !who.roofed && (nearest == nullptr || Flat(m_position, who.feet) < Flat(m_position, nearest->feet)))
        {
            nearest = &who;
        }
        // So many flashes, and then no more
        if (seen->count >= 2 && time - seen->last > 1.4f)
        {
            const int count = std::exchange(seen->count, 0);
            const bool ours = m_talkTo < 0 || m_talkTo == who.id;
            if (ours && who.alive && !who.roofed && glm::distance(m_head, who.feet) < 180.0f && Sees(world, who))
            {
                m_talkTo = who.id;
                m_talkUntil = time + 11.0f;
                if (m_talked == 0)
                {
                    // The same back
                    m_signal = std::min(count, 5);
                }
                else if (m_askedFor == 0)
                {
                    // One more than that, and it waits to have it back
                    m_askedFor = count >= 5 ? 2 : count + 1;
                    m_signal = m_askedFor;
                }
                else if (count == m_askedFor)
                {
                    // Satisfied: it calls, and goes on its way
                    m_signal = kCall;
                    m_calmUntil = time + 90.0f;
                    m_talkUntil = time + 5.0f;
                    m_askedFor = 0;
                }
                else
                {
                    // Not what it was after
                    m_talkTo = -1;
                    m_talked = 0;
                    m_askedFor = 0;
                    m_target = who.id;
                    m_targetAt = who.feet;
                    m_lastSeen = time;
                    m_calmUntil = -1.0f;
                    continue;
                }
                ++m_talked;
                m_signalSince = time;
            }
        }
        with = who.id == m_talkTo && who.alive && !who.roofed ? &who : with;
    }
    if (time < m_calmUntil)
    {
        for (auto& [id, aware] : m_aware)
        {
            aware = std::min(aware, 0.3f);
        }
        m_target = -1;
        if (m_mode != Mode::Roam && with == nullptr)
        {
            Enter(Mode::Roam, time, "going on its way");
        }
    }
    if (with != nullptr)
    {
        Enter(Mode::Notice, time, m_askedFor > 0 ? "waiting for its flashes to be given back" : "answering a torch with its lights");
        m_modeSince = time;
        m_velocity *= std::max(1.0f - dt * 3.0f, 0.0f);
        m_lookAt = with->feet + glm::vec3(0.0f, with->height * 0.7f, 0.0f);
        m_shownAt = m_position;
        m_shownYaw = m_yaw;
        return true;
    }
    // Now and then it calls, to whatever may be there
    if (m_nextCall < 0.0f)
    {
        m_nextCall = time + 25.0f + static_cast<float>(m_seed % 40u);
    }
    if (m_mode == Mode::Roam && m_target < 0 && time > m_nextCall && nearest != nullptr && Flat(m_position, nearest->feet) < 260.0f)
    {
        m_nextCall = time + 80.0f + static_cast<float>(m_seed % 50u);
        m_signal = kCall;
        m_signalSince = time;
    }
    return false;
}

void Giant::SetSearches(bool searches)
{
    searches = searches && m_kind == GiantKind::Walker;
    if (searches == m_searches)
    {
        return;
    }
    m_searches = searches;
    if (searches)
    {
        GrowLamps();
        MakeStrands(m_meshes);
        return;
    }
    while (!m_strands.empty() && m_strands.back().lamp)
    {
        m_strands.pop_back();
    }
    // Their entities go with them
    MakeStrands(m_meshes);
    m_lamps.clear();
}

bool Giant::LampWanted(float clock) const
{
    if (m_lampHeld >= 0 || m_mode == Mode::Dead)
    {
        return m_lampHeld > 0 && m_mode != Mode::Dead;
    }
    // Put out as it stops to listen, and for a while now and then as it goes about
    const float phase = static_cast<float>(m_seed % 97u) / 97.0f;
    const auto off = [&](float every, float share)
    {
        const float t = clock / every + phase;
        return t - std::floor(t) > 1.0f - share;
    };
    switch (m_mode)
    {
    case Mode::Notice: return false;
    case Mode::Roam: return !off(52.0f, 0.3f);
    case Mode::Linger: return !off(17.0f, 0.4f);
    default: return !m_frozen;
    }
}

bool Giant::TakeWindowSmash(glm::vec3& at, glm::vec3& way)
{
    at = m_windowAt;
    way = -m_windowOut;
    return std::exchange(m_windowSmashed, false);
}

std::vector<Giant::Blow> Giant::TakeBlows()
{
    return std::exchange(m_blows, {});
}

std::vector<glm::vec3> Giant::TakeFootfalls()
{
    return std::exchange(m_footfalls, {});
}

bool Giant::TakeCall()
{
    return std::exchange(m_call, false);
}

std::vector<glm::vec3> Giant::TakeSlams()
{
    std::vector<glm::vec3> out;
    out.swap(m_slamsDown);
    return out;
}

Giant::ShownExtras Giant::Extras(float time) const
{
    ShownExtras extras;
    extras.peek = m_peekWanted;
    extras.frozen = m_frozen;
    extras.reachingIn = m_reachingIn;
    extras.eats = m_eats;
    extras.lowering = m_lowering;
    extras.holding = m_holding;
    extras.reachDoor = m_reachDoor;
    extras.reachInside = m_reachInside;
    extras.thrown = m_throwSince >= 0.0f ? time - m_throwSince : -1.0f;
    extras.pullOut = std::max(m_pullOutUntil - time, 0.0f);
    const float said = time - m_signalSince;
    if (m_kind == GiantKind::Swimmer)
    {
        extras.signal = m_signal;
        extras.signalFor = m_signal == kTail ? std::max(said, 0.0f) : 0.0f;
        return extras;
    }
    extras.signal = said >= 0.0f && SignalLit(m_signal, said) >= 0.0f ? m_signal : 0;
    extras.signalFor = extras.signal > 0 ? said : 0.0f;
    return extras;
}

void Giant::SetShownExtras(const ShownExtras& extras, float time)
{
    m_peekWanted = extras.peek;
    // Its own clock kept for it, unless that is well out
    if (const float since = time - extras.signalFor; extras.signal != m_signal || std::abs(since - m_signalSince) > 0.45f)
    {
        m_signalSince = since;
    }
    m_signal = extras.signal;
    m_frozen = extras.frozen;
    m_reachingIn = extras.reachingIn;
    m_eats = extras.eats;
    m_lowering = extras.lowering;
    m_holding = extras.holding;
    m_reachDoor = extras.reachDoor;
    m_reachInside = extras.reachInside;
    // The same moment in it, by this machine's clock
    const float throwSince = extras.thrown >= 0.0f ? time - extras.thrown : -1.0f;
    if (throwSince < 0.0f || m_throwSince < 0.0f || std::abs(throwSince - m_throwSince) > 0.3f)
    {
        m_throwSince = throwSince;
    }
    m_pullOutUntil = extras.pullOut > 0.0f ? time + extras.pullOut : -1.0f;
}

void Giant::SetShown(const glm::vec3& at, float yaw, Mode mode, const glm::vec3& lookAt, float strike, const glm::vec3& strikeAt)
{
    m_shownOnly = true;
    m_shownAt = at;
    m_shownYaw = yaw;
    m_mode = mode;
    m_lookAt = lookAt;
    m_strike = strike;
    m_strikeAt = strikeAt;
}

void Giant::Animate(const GiantWorld& world, float time, float dt)
{
    // A strider's blow coming down
    if (m_kind == GiantKind::Walker)
    {
        if (m_mode == Mode::Strike && m_strike >= kStrikeWindup / kStrikeAll && !m_slammed)
        {
            m_slammed = true;
            if (m_slamsDown.size() < 4)
            {
                m_slamsDown.push_back(m_strikeAt);
            }
        }
        else if (m_mode != Mode::Strike)
        {
            m_slammed = false;
        }
    }
    if (m_shownOnly)
    {
        const glm::vec3 before = m_position;
        m_position += (m_shownAt - m_position) * std::min(dt * 6.0f, 1.0f);
        m_yaw = Wrap(m_yaw + Wrap(m_shownYaw - m_yaw) * std::min(dt * 6.0f, 1.0f));
        m_velocity = dt > 0.0f ? (m_position - before) / dt : glm::vec3(0.0f);
    }
    // Its lights, on every machine from what it is doing
    {
        const bool stalking = m_kind == GiantKind::Swimmer && m_mode == Mode::Hunt;
        const bool still = m_kind == GiantKind::Walker && m_mode == Mode::Notice;
        const float darkWanted = stalking ? 1.0f : still ? 0.75f : 0.0f;
        m_dark += (darkWanted - m_dark) * std::min(dt * (darkWanted > m_dark ? 1.5f : 6.0f), 1.0f);
        const float flare = m_kind == GiantKind::Swimmer && m_mode == Mode::Strike ? 3.0f : 1.0f;
        // Out of its eyes slowly, dead
        m_life = m_mode == Mode::Dead ? std::max(m_life - dt / 7.0f, 0.0f) : 1.0f;
        const float lit = (1.0f - m_dark) * flare * m_life * m_life;
        if (MeshRenderer* renderer = m_glowEntity.IsValid() ? m_scene.GetMeshRenderer(m_glowEntity) : nullptr)
        {
            renderer->material.emissive = (glm::length(m_look.glow) > 0.01f ? m_look.glow : m_look.eyeGlow) * 3.0f * lit;
        }
        if (MeshRenderer* renderer = m_eyeEntity.IsValid() ? m_scene.GetMeshRenderer(m_eyeEntity) : nullptr)
        {
            if (glm::length(renderer->material.emissive) > 0.0f || lit > 0.0f)
            {
                renderer->material.emissive = m_look.eyeGlow * (m_eyesGlow ? 1.6f : 0.08f) * lit;
                renderer->material.baseColor = glm::mix(glm::vec3(0.015f), FadedEye(m_look.eyeGlow), 1.0f - m_life);
            }
        }
    }
    if (m_kind == GiantKind::Walker)
    {
        AnimateWalker(world, time, dt);
        MoveLamps(world, time, dt);
    }
    else
    {
        AnimateSwimmer(world, time, dt);
    }
}

} // namespace pred
