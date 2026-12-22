#include "Game/World/StormWall.h"

#include "Engine/Core/ParallelFor.h"
#include "Engine/Render/Sdf.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr int kAlong = 150;
constexpr int kUp = 26;
constexpr float kHalf = 2100.0f;
constexpr float kClosest = 80.0f; // never nearer the eye: by then the air round it is as thick

// Heads of cloud, round where they swell and creased between
float Billow(const glm::vec3& p, uint32_t seed)
{
    const float n = std::abs(Sdf::Fbm(p, seed, 2) * 2.0f - 1.0f);
    return 1.0f - std::min(n * 2.6f, 1.0f);
}

uint32_t Paint(const glm::vec3& c)
{
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(c.r) | (byte(c.g) << 8) | (byte(c.b) << 16) | (255u << 24);
}
} // namespace

MeshData StormWall::Shape(float seconds, bool dust, const glm::vec3& own, float near)
{
    // x along it, y up, z the way it goes
    MeshData mesh;
    mesh.vertices.resize(static_cast<size_t>(kAlong + 1) * (kUp + 1));
    const float most = dust ? 230.0f : 170.0f;
    ParallelFor(static_cast<size_t>(kAlong + 1), [&](size_t first, size_t last)
                {
                    for (size_t i = first; i < last; ++i)
                    {
                        const float u = static_cast<float>(i) / kAlong * 2.0f - 1.0f;
                        const float x = near * (1.0f - u * u) + kHalf * (0.3f * u + 0.7f * u * u * u);
                        const float aside = x / kHalf;
                        const float tall = most * (1.0f - 0.5f * aside * aside) * (0.7f + 0.6f * Sdf::Fbm({x / 420.0f, seconds * 0.01f, 3.0f}, 5u, 3));
                        // Down into the ground at its ends
                        const float ends = 1.0f - 1.1f * glm::smoothstep(0.7f, 1.0f, std::abs(aside));
                        const float bow = -300.0f * aside * aside + 160.0f * (Sdf::Fbm({x / 520.0f, seconds * 0.008f, 9.0f}, 8u, 2) - 0.5f);
                        for (int j = 0; j <= kUp; ++j)
                        {
                            const float t = static_cast<float>(j) / kUp;
                            // Up its face to three quarters, then back over the top
                            const float face = std::min(t / 0.75f, 1.0f);
                            const float over = std::max(t - 0.75f, 0.0f) / 0.25f;
                            const float a = face * 1.5708f;
                            glm::vec3 p{x, tall * ends * std::sin(a * 0.92f) - 40.0f, bow + 45.0f * std::sin(face * 2.4f) - 260.0f * over * over - 30.0f * over};
                            const glm::vec3 out = glm::normalize(glm::vec3(0.0f, 0.25f + 0.75f * t, 1.0f - 0.55f * face));
                            const glm::vec3 q{x, p.y - seconds * 5.0f, p.z * 0.6f + seconds * 2.0f};
                            const float big = Billow(q / 260.0f, 21u);
                            const float mid = Billow(q / 115.0f + glm::vec3(4.0f), 22u);
                            const float small = Billow(q / 48.0f + glm::vec3(9.0f), 23u);
                            p += out * ((big - 0.4f) * 62.0f + (mid - 0.4f) * 36.0f * (0.5f + 0.5f * big) + (small - 0.4f) * 20.0f * (0.4f + 0.6f * mid)) * std::min(face * 4.0f + 0.35f, 1.0f);
                            MeshVertex& vertex = mesh.vertices[i * (kUp + 1) + static_cast<size_t>(j)];
                            vertex.position = p;
                            const float crease = 0.42f + 0.58f * (0.35f * big + 0.35f * mid + 0.3f * small);
                            vertex.color = Paint(own * crease * (0.72f + 0.28f * face));
                        }
                    }
                }, 8);
    mesh.indices.reserve(static_cast<size_t>(kAlong) * kUp * 6);
    for (uint32_t i = 0; i < kAlong; ++i)
    {
        for (uint32_t j = 0; j < kUp; ++j)
        {
            const uint32_t a = i * (kUp + 1) + j;
            const uint32_t b = a + kUp + 1;
            mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    std::vector<glm::vec3> normals(mesh.vertices.size(), glm::vec3(0.0f));
    for (size_t k = 0; k + 2 < mesh.indices.size(); k += 3)
    {
        const glm::vec3 p = mesh.vertices[mesh.indices[k]].position;
        const glm::vec3 face = glm::cross(mesh.vertices[mesh.indices[k + 1]].position - p, mesh.vertices[mesh.indices[k + 2]].position - p);
        for (size_t c = 0; c < 3; ++c)
        {
            normals[mesh.indices[k + c]] += face;
        }
    }
    for (size_t v = 0; v < normals.size(); ++v)
    {
        mesh.vertices[v].normal = glm::length(normals[v]) > 1.0e-6f ? glm::normalize(normals[v]) : glm::vec3(0.0f, 0.0f, 1.0f);
    }
    return mesh;
}

void StormWall::Update(Scene& scene, MeshLibrary& meshes, const Weather::Front& front, bool dust, const glm::vec3& middle, const glm::vec2& way, double clock,
                       const glm::vec3& own, const glm::vec3& light, const glm::vec3& eye)
{
    if (front.due > kSeen || front.due < -7.0f)
    {
        Clear(scene, meshes);
        return;
    }
    const float seconds = static_cast<float>(std::fmod(clock, 7200.0));
    m_own = own;
    m_dust = dust;
    const glm::vec2 from{eye.x - middle.x, eye.z - middle.z};
    m_shape = Shape(seconds, dust, own, std::clamp(from.x * way.y - from.y * way.x, -500.0f, 500.0f));
    AABB bounds;
    bounds.min = glm::vec3(1.0e9f);
    bounds.max = glm::vec3(-1.0e9f);
    for (const MeshVertex& vertex : m_shape.vertices)
    {
        bounds.min = glm::min(bounds.min, vertex.position);
        bounds.max = glm::max(bounds.max, vertex.position);
    }
    if (!Up())
    {
        m_mesh = meshes.CreateDynamic(m_shape, "storm_wall");
        Material material = Material::Diffuse(glm::vec3(0.35f), 1.0f);
        material.weathering = 0.0f;
        material.emissiveByColour = true;
        m_entity = scene.CreateMeshEntity("storm_wall", Transform{}, m_mesh, material);
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_entity))
        {
            renderer->castsShadow = false;
            renderer->blocksSky = false;
            renderer->farVisible = true;
        }
    }
    else
    {
        meshes.UpdateDynamic(m_mesh, m_shape.vertices, bounds);
    }
    // Light goes about inside it, so no side of it is dark
    if (MeshRenderer* renderer = scene.GetMeshRenderer(m_entity))
    {
        renderer->material.emissive = light * 0.62f;
    }
    // Coming up over the skyline as it first shows
    const float risen = glm::smoothstep(kSeen, kSeen - 45.0f, front.due);
    const float along = std::min(-front.due * kSpeed, glm::dot(from, way) - kClosest);
    m_at.position = {middle.x + way.x * along, middle.y - 90.0f * (1.0f - risen), middle.z + way.y * along};
    m_at.rotation = glm::angleAxis(std::atan2(way.x, way.y), glm::vec3(0.0f, 1.0f, 0.0f));
    m_soft = risen * (1.0f - glm::smoothstep(-1.0f, -6.0f, front.due));
    if (Transform* transform = scene.GetTransform(m_entity))
    {
        *transform = m_at;
    }
}

void StormWall::Clear(Scene& scene, MeshLibrary& meshes)
{
    if (Up())
    {
        scene.Destroy(m_entity);
        meshes.Release(m_mesh);
        m_entity = Entity{};
        m_mesh = MeshHandle{};
        m_soft = 0.0f;
    }
}

void StormWall::Sprites(std::vector<Sprite>& out, const glm::vec3& light, const glm::vec3& fogColour, float fogStart, float fogEnd, const glm::vec3& eye) const
{
    if (!Up() || m_soft <= 0.01f)
    {
        return;
    }
    // Soft along its top, where it comes apart, and along its foot, where it drags on the ground; all over its face close to
    for (int i = 1; i < kAlong; i += 2)
    {
        for (const int j : {0, 4, 8, 12, 15, kUp * 3 / 4 - 1})
        {
            const bool edge = j == 0 || j == kUp * 3 / 4 - 1;
            const MeshVertex& vertex = m_shape.vertices[static_cast<size_t>(i) * (kUp + 1) + static_cast<size_t>(j)];
            const uint32_t key = static_cast<uint32_t>(i) * 131u + static_cast<uint32_t>(j);
            const float roll = static_cast<float>(key % 97u) * 0.4f;
            Sprite sprite;
            sprite.size = (j == 0 ? 95.0f : edge ? 120.0f : 75.0f) * (0.7f + 0.006f * static_cast<float>(key % 89u));
            sprite.at = m_at.position + m_at.rotation * (vertex.position + glm::vec3(0.0f, j == 0 ? sprite.size * 0.2f : -sprite.size * 0.05f, j == 0 ? 18.0f : 0.0f));
            float distance = glm::distance(sprite.at, eye);
            // Clear of the mass behind it, so it is not cut by it
            const float forward = std::min(sprite.size * 0.45f, distance * 0.4f);
            sprite.at += (eye - sprite.at) / std::max(distance, 1.0f) * forward;
            distance -= forward;
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.42f + 0.002f * static_cast<float>(key % 53u);
            sprite.turn = roll;
            sprite.alpha = (j == 0 ? 0.6f : 0.5f) * (edge ? 1.0f : glm::smoothstep(750.0f, 350.0f, distance)) * m_soft * glm::smoothstep(sprite.size * 0.25f, sprite.size * 0.8f, distance);
            if (sprite.alpha < 0.01f)
            {
                continue;
            }
            const float fog = std::clamp((distance - fogStart) / std::max(fogEnd - fogStart, 1.0f), 0.0f, 0.9f);
            sprite.colour = glm::mix(m_own * light * (0.62f + 0.03f * static_cast<float>(key % 11u)), fogColour, fog);
            out.push_back(sprite);
        }
    }
}

} // namespace pred
