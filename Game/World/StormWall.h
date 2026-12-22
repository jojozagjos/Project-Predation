#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Render/SpriteRenderer.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/Weather.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// The front of a storm coming over the land: one rolling mass of dust or snow, and what comes loose off it
class StormWall
{
public:
    // `middle` the site's, `way` the wind blows, `own` the colour of what is in it
    void Update(Scene& scene, MeshLibrary& meshes, const Weather::Front& front, bool dust, const glm::vec3& middle, const glm::vec2& way, double clock, const glm::vec3& own,
                const glm::vec3& light, const glm::vec3& eye);
    void Clear(Scene& scene, MeshLibrary& meshes);
    void Sprites(std::vector<Sprite>& out, const glm::vec3& light, const glm::vec3& fogColour, float fogStart, float fogEnd, const glm::vec3& eye) const;
    bool Up() const { return m_entity != Entity{}; }

    // Its shape: from the ground up and back over its top, finest at `near` along it
    static MeshData Shape(float seconds, bool dust, const glm::vec3& own, float near);
    static constexpr float kSpeed = 16.0f;
    static constexpr float kSeen = 170.0f; // seconds off when it first shows

private:
    MeshData m_shape;
    MeshHandle m_mesh;
    Entity m_entity{};
    Transform m_at;
    glm::vec3 m_own{0.5f};
    bool m_dust = true;
    float m_soft = 0.0f;
};

} // namespace pred
