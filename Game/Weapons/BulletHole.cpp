#include "Game/Weapons/BulletHole.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

#include <cmath>
#include <cstdint>

namespace pred
{
MeshData BuildBulletHoleShape()
{
    // A crater, not a disc
    constexpr int kSides = 20;
    constexpr float kLip = 0.024f;    // the outer edge, on the surface
    constexpr float kMouth = 0.015f;  // the steepest part of the wall
    constexpr float kFloor = 0.007f;  // the pit
    constexpr float kProud = 0.0008f; // how far the lip stands out
    constexpr float kDeep = 0.003f;   // and how far the floor is sunk

    MeshData shape;
    const auto ring = [&](float radius, float height, const glm::vec3& normal)
    {
        for (int i = 0; i < kSides; ++i)
        {
            const float angle = glm::two_pi<float>() * static_cast<float>(i) / kSides;
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            MeshVertex vertex;
            vertex.position = {c * radius, height, s * radius};
            vertex.normal = glm::normalize(glm::vec3(c * normal.x, normal.y, s * normal.x));
            vertex.uv = {0.5f + 0.5f * c, 0.5f + 0.5f * s};
            shape.vertices.push_back(vertex);
        }
    };

    MeshVertex pit;
    pit.position = {0.0f, -kDeep, 0.0f};
    pit.normal = {0.0f, 1.0f, 0.0f};
    pit.uv = {0.5f, 0.5f};
    shape.vertices.push_back(pit);

    // Normals as (outwards, up)
    ring(kFloor, -kDeep, {-0.35f, 0.94f, 0.0f});        // 1: the floor starting to turn up
    ring(kMouth, -kDeep * 0.35f, {-0.70f, 0.71f, 0.0f}); // 1 + kSides
    ring(kLip, kProud, {0.25f, 0.97f, 0.0f});           // 1 + 2 * kSides

    // Wound so every face points along +Y
    for (int i = 0; i < kSides; ++i)
    {
        const auto next = static_cast<uint32_t>((i + 1) % kSides);
        const auto here = static_cast<uint32_t>(i);
        shape.indices.push_back(0);
        shape.indices.push_back(1 + next);
        shape.indices.push_back(1 + here);
        for (uint32_t band = 0; band < 2; ++band)
        {
            const uint32_t inner = 1 + band * kSides;
            const uint32_t outer = 1 + (band + 1) * kSides;
            shape.indices.push_back(inner + here);
            shape.indices.push_back(inner + next);
            shape.indices.push_back(outer + next);
            shape.indices.push_back(inner + here);
            shape.indices.push_back(outer + next);
            shape.indices.push_back(outer + here);
        }
    }
    return shape;
}

BulletHolePlacement ConformBulletHole(const MeshData& shape, const PhysicsWorld& physics,
                                      const glm::vec3& at, const glm::vec3& normal, float spin,
                                      float size)
{
    BulletHolePlacement placed;
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    const glm::vec3 out =
        glm::length(normal) > 1e-4f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);

    // The shortest turn from the shape's +Y onto the surface normal
    const glm::quat face = glm::dot(up, out) < -0.9999f
                               ? glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f))
                               : glm::rotation(up, out);
    placed.rotation = face * glm::angleAxis(spin, up);
    placed.position = at;
    const glm::quat toLocal = glm::inverse(placed.rotation);

    // How far either side of the tangent plane to look for the surface
    constexpr float kProbe = 0.04f;
    // What a vertex with nothing under it tries next
    constexpr float kPulls[] = {1.0f, 0.75f, 0.5f, 0.25f, 0.0f};

    placed.mesh = shape;
    for (MeshVertex& vertex : placed.mesh.vertices)
    {
        const glm::vec3 footprint{vertex.position.x * size, 0.0f, vertex.position.z * size};
        const float height = vertex.position.y * size;
        const glm::vec3 shapeNormal = placed.rotation * vertex.normal;

        glm::vec3 surface = at + placed.rotation * footprint;
        glm::vec3 surfaceNormal = out;
        bool found = false;
        for (const float pull : kPulls)
        {
            const glm::vec3 above = at + placed.rotation * (footprint * pull) + out * kProbe;
            const RayHit hit = physics.RayCast(above, -out, kProbe * 2.0f);
            // A hit at the very start of the ray is a ray that began inside something
            if (hit && hit.distance > 1e-4f && glm::dot(hit.normal, out) > 0.2f)
            {
                surface = hit.position;
                surfaceNormal = glm::normalize(hit.normal);
                found = true;
                if (pull < 1.0f)
                {
                    ++placed.pulledIn;
                }
                else
                {
                    ++placed.conformed;
                }
                break;
            }
        }

        const glm::quat bend = found ? glm::rotation(out, surfaceNormal) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        const glm::vec3 world = surface + surfaceNormal * (kBulletHoleStandOff + height);
        vertex.position = toLocal * (world - at);
        vertex.normal = glm::normalize(toLocal * (bend * shapeNormal));
    }
    return placed;
}

} // namespace pred
