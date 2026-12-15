#pragma once

#include "Engine/Scene/Scene.h"

#include <cstdint>
#include <vector>

#include <glm/vec3.hpp>

namespace pred
{
class MeshLibrary;

// How a burst of particles looks and moves
struct ParticleLook
{
    glm::vec3 colour{1.0f};
    glm::vec3 endColour{1.0f};
    float glow = 0.0f;       // emissive, at the start
    float size = 0.03f;
    float endSize = 0.01f;
    float life = 0.4f;       // seconds, give or take a third
    float speed = 4.0f;      // metres a second, give or take a half
    float spread = 0.6f;     // radians either side of the direction
    float gravity = 9.8f;
    float drag = 1.0f;
    float bounce = 0.3f;     // off the floor it meets
    bool streak = false;
    bool vanishOnLanding = false;
    bool filmed = false;          // thrown in a cinematic
};

// Sparks, chips, smoke-less bits
class Particles
{
public:
    // A burst of `count`, from `at`, about `direction`
    void Emit(Scene& scene, MeshLibrary& meshes, const glm::vec3& at, const glm::vec3& direction, int count, const ParticleLook& look,
              float floor = -1.0e9f);
    void Update(Scene& scene, float dt);
    void Clear(Scene& scene);

    // The looks the game uses
    static ParticleLook Sparks();
    static ParticleLook Chips(const glm::vec3& colour);
    static ParticleLook FlareSparks();
    static ParticleLook Exhaust();
    static ParticleLook SnowSpray();
    static ParticleLook PadGrit(const glm::vec3& ground);

private:
    struct Particle
    {
        Entity entity;
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        float age = 0.0f;
        float life = 0.0f;
        float floor = -1.0e9f;
        bool alive = false;
        ParticleLook look;
    };
    Particle* Take(Scene& scene, MeshLibrary& meshes);
    std::vector<Particle> m_pool;
    size_t m_next = 0;
    uint32_t m_seed = 0xC0FFEEu;
};

} // namespace pred
