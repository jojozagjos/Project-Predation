#include "Game/World/PaneBreak.h"

#include "Game/Creature/CreatureTraits.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace pred
{
namespace
{
constexpr float kThick = 0.008f;
constexpr float kBevel = 0.0022f; // the pale line of a crack, half of it

// `shape` cut to the side of the line through `on` that `keep` points to
std::vector<glm::vec2> Cut(const std::vector<glm::vec2>& shape, const glm::vec2& on, const glm::vec2& keep)
{
    std::vector<glm::vec2> out;
    for (size_t k = 0; k < shape.size(); ++k)
    {
        const glm::vec2& a = shape[k];
        const glm::vec2& b = shape[(k + 1) % shape.size()];
        const float da = glm::dot(a - on, keep);
        const float db = glm::dot(b - on, keep);
        if (da >= 0.0f)
        {
            out.push_back(a);
        }
        if ((da >= 0.0f) != (db >= 0.0f))
        {
            out.push_back(glm::mix(a, b, da / (da - db)));
        }
    }
    return out;
}

float Area(const std::vector<glm::vec2>& shape)
{
    float twice = 0.0f;
    for (size_t k = 0; k < shape.size(); ++k)
    {
        const glm::vec2& a = shape[k];
        const glm::vec2& b = shape[(k + 1) % shape.size()];
        twice += a.x * b.y - a.y * b.x;
    }
    return twice * 0.5f;
}

// `shape` about its own middle, broken across so many times
std::vector<std::vector<glm::vec2>> Broken(const std::vector<glm::vec2>& shape, int times, float reach, SeededRandom& random)
{
    std::vector<std::vector<glm::vec2>> parts{shape};
    float way = random.Range(0.0f, glm::pi<float>());
    for (int cut = 0; cut < times; ++cut)
    {
        const glm::vec2 keep{std::cos(way), std::sin(way)};
        const glm::vec2 on = keep * (random.Range(-0.22f, 0.22f) * reach);
        way += glm::pi<float>() / static_cast<float>(times) + random.Range(-0.3f, 0.3f);
        std::vector<std::vector<glm::vec2>> next;
        for (const std::vector<glm::vec2>& part : parts)
        {
            for (const float side : {1.0f, -1.0f})
            {
                std::vector<glm::vec2> half = Cut(part, on, keep * side);
                if (half.size() >= 3 && std::abs(Area(half)) > 1.0e-6f)
                {
                    next.push_back(std::move(half));
                }
            }
        }
        parts = std::move(next);
    }
    return parts;
}

// Whether both are on one side of `shape`
bool OnOutline(const std::vector<glm::vec2>& shape, const glm::vec2& p, const glm::vec2& q)
{
    for (size_t k = 0; k < shape.size(); ++k)
    {
        const glm::vec2& a = shape[k];
        const glm::vec2 along = shape[(k + 1) % shape.size()] - a;
        const float length = glm::length(along);
        if (length < 1.0e-5f)
        {
            continue;
        }
        const auto off = [&](const glm::vec2& v) { return std::abs((v.x - a.x) * along.y - (v.y - a.y) * along.x) / length; };
        if (off(p) < 1.0e-4f && off(q) < 1.0e-4f)
        {
            return true;
        }
    }
    return false;
}
} // namespace

std::vector<std::vector<glm::vec2>> PaneBreak::Pieces(const glm::vec2& half, const glm::vec2& struck, uint32_t seed)
{
    SeededRandom random(seed * 2654435761u + 77u);
    const glm::vec2 from = glm::clamp(struck, -half * 0.94f, half * 0.94f);
    const float most = 2.2f * glm::length(half) + 0.2f;
    // Cracks out from where it was struck, and others round it, wider apart the further out
    const int spokes = 10 + static_cast<int>(random.Unit() * 5.0f);
    std::vector<float> rings{0.0f};
    for (float r = random.Range(0.05f, 0.08f); r < most; r *= random.Range(1.75f, 2.3f))
    {
        rings.push_back(r);
    }
    rings.push_back(most * 1.6f);
    std::vector<float> ways;
    for (int s = 0; s < spokes; ++s)
    {
        ways.push_back(glm::two_pi<float>() * (static_cast<float>(s) + random.Range(-0.32f, 0.32f)) / static_cast<float>(spokes));
    }
    // Where each crack meets each ring
    std::vector<std::vector<glm::vec2>> meet(rings.size(), std::vector<glm::vec2>(static_cast<size_t>(spokes)));
    for (size_t r = 0; r < rings.size(); ++r)
    {
        for (int s = 0; s < spokes; ++s)
        {
            const float wander = r > 1 && r + 1 < rings.size() ? random.Range(-0.07f, 0.07f) : 0.0f;
            const float a = ways[static_cast<size_t>(s)] + wander;
            const float far = rings[r] * (r + 1 < rings.size() ? random.Range(0.82f, 1.18f) : 1.0f);
            meet[r][static_cast<size_t>(s)] = from + glm::vec2(std::cos(a), std::sin(a)) * far;
        }
    }
    std::vector<std::vector<glm::vec2>> pieces;
    const auto add = [&](std::vector<glm::vec2> shape)
    {
        shape = Cut(shape, {-half.x, 0.0f}, {1.0f, 0.0f});
        shape = Cut(shape, {half.x, 0.0f}, {-1.0f, 0.0f});
        shape = Cut(shape, {0.0f, -half.y}, {0.0f, 1.0f});
        shape = Cut(shape, {0.0f, half.y}, {0.0f, -1.0f});
        if (shape.size() >= 3 && std::abs(Area(shape)) > 1.0e-6f)
        {
            pieces.push_back(std::move(shape));
        }
    };
    for (int s = 0; s < spokes; ++s)
    {
        const auto a = static_cast<size_t>(s);
        const auto b = static_cast<size_t>((s + 1) % spokes);
        add({from, meet[1][a], meet[1][b]});
        for (size_t r = 1; r + 1 < rings.size(); ++r)
        {
            // Now and then a crack goes corner to corner of what would be one piece
            const bool split = rings[r] > 0.15f && random.Unit() < 0.45f;
            if (split)
            {
                add({meet[r][a], meet[r + 1][a], meet[r + 1][b]});
                add({meet[r][a], meet[r + 1][b], meet[r][b]});
            }
            else
            {
                add({meet[r][a], meet[r + 1][a], meet[r + 1][b], meet[r][b]});
            }
        }
    }
    return pieces;
}

PaneBreak::PaneBreak(Scene& scene, MeshLibrary& meshes, const Sheet& sheet, const glm::vec3& at, float hard, bool burst, uint32_t seed)
    : m_scene(scene), m_meshes(meshes), m_sheet(sheet)
{
    SeededRandom random(seed * 40503u + 11u);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    const glm::vec3 through = glm::normalize(sheet.through);
    const glm::vec3 across = glm::normalize(glm::cross(up, through));
    const glm::vec2 struck{glm::dot(at - sheet.centre, across), glm::dot(at - sheet.centre, up)};
    const glm::vec2 half = sheet.size * 0.5f;
    const float punched = burst ? 0.7f : 0.13f;
    const std::vector<std::vector<glm::vec2>> shapes = Pieces(half, struck, seed);
    for (const std::vector<glm::vec2>& shape : shapes)
    {
        glm::vec2 middle{0.0f};
        for (const glm::vec2& p : shape)
        {
            middle += p / static_cast<float>(shape.size());
        }
        Piece piece;
        piece.at = sheet.centre + across * middle.x + up * middle.y;
        std::vector<glm::vec2> outline;
        piece.reach = 0.0f;
        for (const glm::vec2& p : shape)
        {
            outline.push_back(p - middle);
            piece.reach = std::max(piece.reach, glm::length(outline.back()));
        }
        const auto put = [&](MeshData& mesh, const std::array<glm::vec3, 3>& corners, const glm::vec3& normal)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            const bool out = glm::dot(glm::cross(corners[1] - corners[0], corners[2] - corners[0]), normal) >= 0.0f;
            for (const glm::vec3& corner : corners)
            {
                MeshVertex vertex;
                vertex.position = corner;
                vertex.normal = normal;
                mesh.vertices.push_back(vertex);
            }
            mesh.indices.insert(mesh.indices.end(), {first, first + (out ? 1u : 2u), first + (out ? 2u : 1u)});
        };
        piece.chip = m_chips.size();
        const int breaks = piece.reach < 0.06f ? 0 : piece.reach < 0.14f ? 1 : piece.reach < 0.28f ? 2 : 3;
        for (const std::vector<glm::vec2>& part : Broken(outline, breaks, piece.reach, random))
        {
            Chip chip;
            chip.face = static_cast<uint32_t>(m_faces.vertices.size());
            chip.edge = static_cast<uint32_t>(m_edges.vertices.size());
            const size_t n = part.size();
            std::vector<glm::vec3> rim(n);
            std::vector<glm::vec3> inset(n);
            for (size_t k = 0; k < n; ++k)
            {
                const float length = glm::length(part[k]);
                rim[k] = across * part[k].x + up * part[k].y;
                inset[k] = OnOutline(outline, part[k], part[k]) ? rim[k] * std::max(1.0f - kBevel * 1.6f / std::max(length, 1.0e-4f), 0.3f) : rim[k];
                chip.off += rim[k] / static_cast<float>(n);
            }
            for (const float side : {1.0f, -1.0f})
            {
                const glm::vec3 deep = through * (side * kThick * 0.5f);
                for (size_t k = 1; k + 1 < n; ++k)
                {
                    put(m_faces, {inset[0] + deep, inset[k] + deep, inset[k + 1] + deep}, through * side);
                }
                for (size_t k = 0; k < n; ++k)
                {
                    const size_t next = (k + 1) % n;
                    const glm::vec3 along = rim[next] - rim[k];
                    if (glm::length(along) < 1.0e-4f || !OnOutline(outline, part[k], part[next]))
                    {
                        continue;
                    }
                    glm::vec3 beside = glm::normalize(glm::cross(along, through));
                    beside = glm::dot(beside, rim[k] + rim[next]) < 0.0f ? -beside : beside;
                    const glm::vec3 normal = glm::normalize(beside + through * (side * 0.8f));
                    put(m_edges, {rim[k], rim[next], inset[next] + deep}, normal);
                    put(m_edges, {rim[k], inset[next] + deep, inset[k] + deep}, normal);
                }
            }
            chip.faces = static_cast<uint32_t>(m_faces.vertices.size()) - chip.face;
            chip.edges = static_cast<uint32_t>(m_edges.vertices.size()) - chip.edge;
            m_chips.push_back(chip);
        }
        piece.chips = m_chips.size() - piece.chip;

        // Knocked clean out where it was struck; the rest holds a moment, then lets go from there outward
        const float off = glm::distance(middle, struck);
        if (off < punched)
        {
            piece.falls = 0.02f * random.Unit();
        }
        else if (burst)
        {
            piece.falls = 0.05f + 0.22f * off + 0.3f * random.Unit() * random.Unit();
        }
        else
        {
            // Less of it shaken loose the further from the hole
            piece.stays = random.Unit() > 0.65f * std::exp(-(off - punched) / 0.16f);
            piece.falls = 0.08f + 1.4f * random.Unit() * random.Unit();
        }
        piece.area = std::abs(Area(shape));
        piece.framed = std::any_of(shape.begin(), shape.end(), [&](const glm::vec2& p) { return half.x - std::abs(p.x) < 0.002f || half.y - std::abs(p.y) < 0.002f; });
        const float thrown = hard * std::exp(-(burst ? 1.1f : 3.5f) * off);
        const float side = random.Unit() < 0.78f ? 1.0f : -1.0f;
        piece.velocity = through * (thrown * random.Range(0.6f, 1.2f) + side * random.Range(0.25f, 0.6f)) + across * (random.Range(-0.25f, 0.25f) + thrown * (middle.x - struck.x) * 0.5f) +
                         up * (thrown * random.Range(-0.1f, 0.25f));
        // Tipped out over its own foot
        piece.spin = across * (side * random.Range(0.8f, 2.6f) * (1.0f + 0.6f * thrown)) + through * random.Range(-1.6f, 1.6f) * (1.0f + thrown * 0.5f) + up * random.Range(-0.8f, 0.8f);
        // Each lies a hair out of true once it is cracked, so each catches the light its own way
        piece.turn = glm::normalize(glm::quat(glm::vec3(random.Range(-0.014f, 0.014f), random.Range(-0.014f, 0.014f), random.Range(-0.014f, 0.014f))));
        m_pieces.push_back(piece);
    }
    for (size_t i = 0; i < shapes.size(); ++i)
    {
        for (size_t j = i + 1; j < shapes.size(); ++j)
        {
            const auto shared = std::count_if(shapes[i].begin(), shapes[i].end(), [&](const glm::vec2& p)
                                              { return std::any_of(shapes[j].begin(), shapes[j].end(), [&](const glm::vec2& q) { return glm::distance(p, q) < 1.0e-3f; }); });
            if (shared >= 2)
            {
                m_pieces[i].beside.push_back(j);
                m_pieces[j].beside.push_back(i);
            }
        }
    }
    DropLoose();
    static uint32_t made = 0;
    const std::string name = "breaking_glass_" + std::to_string(++made);
    m_faceMesh = meshes.CreateDynamic(m_faces, name);
    m_edgeMesh = meshes.CreateDynamic(m_edges, name + "_edges");
    Transform place;
    place.position = sheet.centre;
    m_faceEntity = scene.CreateMeshEntity(name, place, m_faceMesh, sheet.glass);
    m_edgeEntity = scene.CreateMeshEntity(name + "_edges", place, m_edgeMesh, Material::Diffuse({0.62f, 0.74f, 0.7f}, 0.22f));
    for (const Entity entity : {m_faceEntity, m_edgeEntity})
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->castsShadow = false;
        }
    }
    Pose();
}

PaneBreak::~PaneBreak()
{
    m_scene.Destroy(m_faceEntity);
    m_scene.Destroy(m_edgeEntity);
    m_meshes.Release(m_faceMesh);
    m_meshes.Release(m_edgeMesh);
}

bool PaneBreak::Update(float dt, float gravity, std::vector<Landing>& landed)
{
    m_age += dt;
    const glm::vec3 through = glm::normalize(m_sheet.through);
    const float sill = m_sheet.centre.y - m_sheet.size.y * 0.5f;
    bool any = false;
    for (Piece& piece : m_pieces)
    {
        if (piece.down)
        {
            for (size_t k = piece.chip; k < piece.chip + piece.chips; ++k)
            {
                any = Tumble(m_chips[k], dt, gravity) || any;
            }
            continue;
        }
        if (piece.stays)
        {
            continue;
        }
        any = true;
        if (m_age < piece.falls)
        {
            // Slipping a little before it goes
            const float slip = glm::smoothstep(piece.falls - 0.14f, piece.falls, m_age);
            piece.at.y -= slip * dt * 0.09f;
            continue;
        }
        const glm::vec3 was = piece.at;
        piece.velocity.y -= gravity * dt;
        piece.velocity *= std::exp(-0.25f * dt);
        piece.at += piece.velocity * dt;
        const float turned = glm::length(piece.spin) * dt;
        if (turned > 1.0e-5f)
        {
            piece.turn = glm::normalize(glm::angleAxis(turned, glm::normalize(piece.spin)) * piece.turn);
        }
        // Off the sill, to one side of the wall or the other
        const float off = glm::dot(piece.at - m_sheet.centre, through);
        if (piece.at.y - piece.reach * 0.5f < sill && std::abs(off) < 0.16f)
        {
            piece.at += through * ((off < 0.0f ? -1.0f : 1.0f) * dt * 1.6f);
            piece.at.y = std::min(std::max(piece.at.y, was.y - 1.1f * dt), was.y);
            piece.velocity.y = std::max(piece.velocity.y, -1.1f);
        }
        const float floor = off < 0.0f ? m_sheet.floorNear : m_sheet.floorFar;
        if (piece.at.y < floor + piece.reach * 0.35f || m_age > 8.0f)
        {
            piece.down = true;
            Smash(piece, floor);
            landed.push_back({{piece.at.x, floor + 0.02f, piece.at.z}, piece.reach * 2.0f});
        }
    }
    Pose();
    return any;
}

void PaneBreak::Smash(const Piece& piece, float floor)
{
    SeededRandom random(++m_shaken * 7919u);
    const float fell = std::min(std::abs(piece.velocity.y), 7.0f);
    const float round = random.Range(0.0f, glm::two_pi<float>());
    for (size_t k = piece.chip; k < piece.chip + piece.chips; ++k)
    {
        Chip& chip = m_chips[k];
        chip.floor = floor;
        chip.at = piece.at + piece.turn * chip.off;
        chip.at.y = std::max(chip.at.y, floor + 0.02f);
        chip.turn = piece.turn;
        const float way = round + glm::two_pi<float>() * static_cast<float>(k - piece.chip) / static_cast<float>(piece.chips) + random.Range(-0.5f, 0.5f);
        const float out = fell * random.Range(0.08f, 0.32f);
        chip.velocity = glm::vec3(piece.velocity.x, 0.0f, piece.velocity.z) * 0.55f + glm::vec3(std::cos(way) * out, fell * random.Range(0.06f, 0.26f), std::sin(way) * out);
        chip.spin = piece.spin * 0.4f + glm::vec3(random.Range(-1.0f, 1.0f), random.Range(-1.0f, 1.0f), random.Range(-1.0f, 1.0f)) * (2.0f + fell * 1.6f);
    }
}

bool PaneBreak::Tumble(Chip& chip, float dt, float gravity) const
{
    constexpr float kSettles = 0.16f;
    if (chip.settling >= kSettles)
    {
        return false;
    }
    if (chip.settling > 0.0f)
    {
        chip.settling = std::min(chip.settling + dt, kSettles);
        chip.velocity *= std::exp(-14.0f * dt);
        chip.at += chip.velocity * dt;
        chip.at.y = glm::mix(chip.at.y, chip.floor + kThick * 0.6f, std::min(dt * 18.0f, 1.0f));
        chip.turn = glm::normalize(glm::slerp(chip.turn, chip.lies, std::min(dt / std::max(kSettles - chip.settling + dt, 1.0e-4f), 1.0f)));
        return true;
    }
    chip.velocity.y -= gravity * dt;
    chip.at += chip.velocity * dt;
    if (const float turned = glm::length(chip.spin) * dt; turned > 1.0e-5f)
    {
        chip.turn = glm::normalize(glm::angleAxis(turned, glm::normalize(chip.spin)) * chip.turn);
    }
    if (chip.at.y < chip.floor + 0.02f)
    {
        chip.at.y = chip.floor + 0.02f;
        if (chip.velocity.y < -0.7f)
        {
            chip.velocity = glm::vec3(chip.velocity.x * 0.7f, -chip.velocity.y * 0.28f, chip.velocity.z * 0.7f);
            chip.spin *= 0.6f;
        }
        else
        {
            // Down flat, on whichever face is nearer the floor
            const glm::vec3 face = chip.turn * glm::normalize(m_sheet.through);
            chip.lies = glm::normalize(glm::rotation(face, glm::vec3(0.0f, face.y < 0.0f ? -1.0f : 1.0f, 0.0f)) * chip.turn);
            chip.velocity.y = 0.0f;
            chip.settling = 1.0e-4f;
        }
    }
    return true;
}

bool PaneBreak::Standing() const
{
    return std::any_of(m_pieces.begin(), m_pieces.end(), [](const Piece& piece) { return piece.stays; });
}

float PaneBreak::StandingShare() const
{
    float all = 0.0f;
    float up = 0.0f;
    for (const Piece& piece : m_pieces)
    {
        all += piece.area;
        up += piece.stays ? piece.area : 0.0f;
    }
    return up / std::max(all, 1.0e-6f);
}

void PaneBreak::DropLoose()
{
    std::vector<bool> held(m_pieces.size(), false);
    std::vector<size_t> next;
    for (size_t i = 0; i < m_pieces.size(); ++i)
    {
        if (m_pieces[i].stays && m_pieces[i].framed)
        {
            held[i] = true;
            next.push_back(i);
        }
    }
    while (!next.empty())
    {
        const size_t at = next.back();
        next.pop_back();
        for (const size_t beside : m_pieces[at].beside)
        {
            if (m_pieces[beside].stays && !held[beside])
            {
                held[beside] = true;
                next.push_back(beside);
            }
        }
    }
    SeededRandom random(++m_shaken * 104729u);
    for (size_t i = 0; i < m_pieces.size(); ++i)
    {
        if (m_pieces[i].stays && !held[i])
        {
            m_pieces[i].stays = false;
            m_pieces[i].falls = m_age + random.Range(0.08f, 0.6f);
        }
    }
}

void PaneBreak::LetGo()
{
    m_age = 0.0f;
    for (Piece& piece : m_pieces)
    {
        piece.falls = piece.stays ? 0.06f * piece.reach : piece.falls;
        piece.stays = false;
    }
}

std::optional<glm::vec3> PaneBreak::Shot(const glm::vec3& from, const glm::vec3& to)
{
    const glm::vec3 through = glm::normalize(m_sheet.through);
    const float a = glm::dot(from - m_sheet.centre, through);
    const float b = glm::dot(to - m_sheet.centre, through);
    if (a * b > 0.0f || std::abs(a - b) < 1.0e-4f)
    {
        return std::nullopt;
    }
    const glm::vec3 at = glm::mix(from, to, a / (a - b));
    const glm::vec3 way = glm::normalize(to - from);
    SeededRandom random(++m_shaken * 15485863u);
    bool struck = false;
    for (Piece& piece : m_pieces)
    {
        const float off = glm::distance(piece.at, at);
        if (!piece.stays)
        {
            continue;
        }
        if (off < piece.reach + 0.03f)
        {
            piece.stays = false;
            piece.falls = m_age;
            piece.velocity = way * 1.8f + glm::vec3(0.0f, 0.3f, 0.0f);
            struck = true;
        }
        else if (off < piece.reach + 0.5f && random.Unit() < 0.2f)
        {
            piece.stays = false;
            piece.falls = m_age + random.Range(0.05f, 0.7f);
        }
    }
    if (!struck)
    {
        return std::nullopt;
    }
    DropLoose();
    return at;
}

void PaneBreak::Pose()
{
    const auto pose = [&](const MeshData& rest, MeshHandle mesh, bool edges)
    {
        m_posed = rest.vertices;
        AABB bounds;
        bool first = true;
        for (const Piece& piece : m_pieces)
        {
            for (size_t k = piece.chip; k < piece.chip + piece.chips; ++k)
            {
                const Chip& chip = m_chips[k];
                const uint32_t from = edges ? chip.edge : chip.face;
                const uint32_t count = edges ? chip.edges : chip.faces;
                const glm::vec3 at = (piece.down ? chip.at : piece.at) - m_sheet.centre;
                const glm::quat& turn = piece.down ? chip.turn : piece.turn;
                const glm::vec3 about = piece.down ? chip.off : glm::vec3(0.0f);
                for (uint32_t v = from; v < from + count; ++v)
                {
                    MeshVertex& vertex = m_posed[v];
                    vertex.position = at + turn * (vertex.position - about);
                    vertex.normal = turn * vertex.normal;
                    bounds.min = first ? vertex.position : glm::min(bounds.min, vertex.position);
                    bounds.max = first ? vertex.position : glm::max(bounds.max, vertex.position);
                    first = false;
                }
            }
        }
        m_meshes.UpdateDynamic(mesh, m_posed, bounds);
    };
    pose(m_faces, m_faceMesh, false);
    pose(m_edges, m_edgeMesh, true);
}

} // namespace pred
