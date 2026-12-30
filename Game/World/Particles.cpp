#include "Game/World/Particles.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pred
{
namespace
{
constexpr size_t kMost = 1400;
} // namespace

ParticleLook Particles::Sparks()
{
    // Hot metal thrown off where a round struck something hard
    ParticleLook look;
    look.look = Sprite::Look::Spark;
    look.colour = {1.0f, 0.72f, 0.36f};
    look.endColour = {1.0f, 0.26f, 0.05f};
    look.glow = 14.0f;
    look.size = 0.007f;
    look.endSize = 0.003f;
    look.vary = 0.6f;
    look.life = 0.42f;
    look.speed = 7.5f;
    look.spread = 1.15f;
    look.drag = 1.8f;
    look.bounce = 0.4f;
    look.smear = 0.022f;
    return look;
}

ParticleLook Particles::Chips(const glm::vec3& colour)
{
    // Bits of whatever was struck, knocked out of it and falling
    ParticleLook look;
    look.colour = colour;
    look.endColour = colour * 0.9f;
    look.size = 0.013f;
    look.endSize = 0.013f;
    look.vary = 0.75f;
    look.life = 2.2f;
    look.speed = 3.0f;
    look.spread = 0.95f;
    look.drag = 0.6f;
    look.bounce = 0.25f;
    look.spin = 16.0f;
    return look;
}

ParticleLook Particles::Dust(const glm::vec3& colour, float size)
{
    ParticleLook look;
    look.look = Sprite::Look::Puff;
    look.colour = colour;
    look.endColour = colour;
    look.alpha = 0.55f;
    look.size = size * 0.35f;
    look.endSize = size;
    look.life = 0.95f;
    look.speed = 0.9f;
    look.spread = 0.5f;
    look.gravity = 0.1f;
    look.drag = 3.2f;
    look.bounce = 0.0f;
    look.spin = 0.5f;
    return look;
}

ParticleLook Particles::Glass(float speed)
{
    // Pieces that tumble, flash as they turn, and lie where they fall
    ParticleLook look;
    look.look = Sprite::Look::Glass;
    look.colour = {0.86f, 0.97f, 0.95f};
    look.endColour = look.colour;
    look.size = 0.06f;
    look.endSize = 0.06f;
    look.vary = 0.8f;
    look.life = 60.0f;
    look.speed = speed;
    look.spread = 0.55f;
    look.drag = 0.35f;
    look.bounce = 0.18f;
    look.spin = 9.0f;
    return look;
}

ParticleLook Particles::GlassGrains(float speed)
{
    ParticleLook look = Glass(speed * 1.2f);
    look.size = look.endSize = 0.012f;
    look.life = 14.0f;
    look.spread = 0.9f;
    look.spin = 20.0f;
    return look;
}

ParticleLook Particles::Blood()
{
    // Laid out of the wound (Lay), breaking up as it goes
    ParticleLook look;
    look.look = Sprite::Look::Spray;
    look.colour = {0.24f, 0.012f, 0.009f};
    look.endColour = {0.17f, 0.008f, 0.006f};
    look.life = 0.42f;
    look.speed = 1.4f;
    look.gravity = 6.0f;
    look.drag = 1.0f;
    look.bounce = 0.0f;
    return look;
}

ParticleLook Particles::BloodDrops()
{
    ParticleLook look;
    look.look = Sprite::Look::Drop;
    look.colour = {0.22f, 0.011f, 0.008f};
    look.endColour = look.colour;
    look.size = 0.012f;
    look.endSize = 0.01f;
    look.vary = 0.8f;
    look.life = 1.6f;
    look.speed = 3.4f;
    look.spread = 0.8f;
    look.drag = 0.5f;
    look.bounce = 0.0f;
    look.smear = 0.012f;
    look.vanishOnLanding = true;
    look.stains = true;
    return look;
}

ParticleLook Particles::WaterDrops()
{
    ParticleLook look = BloodDrops();
    look.colour = {0.5f, 0.56f, 0.6f};
    look.endColour = look.colour;
    look.alpha = 0.55f;
    look.size = 0.008f;
    look.endSize = 0.007f;
    look.speed = 0.35f;
    look.stains = false;
    return look;
}

ParticleLook Particles::BloodMist()
{
    ParticleLook look = Dust({0.2f, 0.014f, 0.011f}, 0.6f);
    look.alpha = 0.6f;
    look.life = 0.7f;
    look.speed = 1.5f;
    return look;
}

ParticleLook Particles::Feathers(const glm::vec3& colour, float size)
{
    // Knocked loose, stopped by the air at once and rocking down
    ParticleLook look = Chips(colour);
    look.size = size;
    look.endSize = size;
    look.life = 6.0f;
    look.speed = 5.0f;
    look.spread = 1.3f;
    look.gravity = 2.2f;
    look.drag = 3.2f;
    look.bounce = 0.0f;
    look.spin = 3.0f;
    return look;
}

ParticleLook Particles::GunSmoke()
{
    ParticleLook look = Dust({0.62f, 0.63f, 0.65f}, 0.5f);
    look.alpha = 0.075f;
    look.size = 0.07f;
    look.life = 1.3f;
    look.speed = 1.2f;
    look.spread = 0.25f;
    look.gravity = -0.35f;
    look.drag = 2.4f;
    return look;
}

ParticleLook Particles::FlareSparks()
{
    // A burning flare spitting
    ParticleLook look = Sparks();
    look.colour = {1.0f, 0.42f, 0.24f};
    look.endColour = {1.0f, 0.08f, 0.03f};
    look.glow = 10.0f;
    look.size = 0.005f;
    look.endSize = 0.002f;
    look.life = 0.5f;
    look.speed = 2.2f;
    look.spread = 1.0f;
    look.gravity = 3.0f;
    look.drag = 2.2f;
    look.bounce = 0.1f;
    look.smear = 0.03f;
    return look;
}

ParticleLook Particles::FlareSmoke()
{
    ParticleLook look = Dust({0.62f, 0.42f, 0.4f}, 0.75f);
    look.alpha = 0.2f;
    look.size = 0.06f;
    look.life = 2.4f;
    look.speed = 0.7f;
    look.gravity = -0.9f;
    look.drag = 1.6f;
    return look;
}

ParticleLook Particles::AcidFroth()
{
    ParticleLook look;
    look.look = Sprite::Look::Drop;
    look.colour = {0.8f, 0.82f, 0.5f};
    look.endColour = look.colour;
    look.alpha = 0.75f;
    look.size = 0.02f;
    look.endSize = 0.03f;
    look.vary = 0.6f;
    look.life = 0.45f;
    look.speed = 1.3f;
    look.spread = 0.5f;
    look.drag = 1.0f;
    look.bounce = 0.0f;
    look.clear = 0.6f;
    look.vanishOnLanding = true;
    return look;
}

ParticleLook Particles::AcidSmoke()
{
    ParticleLook look = Dust({0.78f, 0.78f, 0.56f}, 0.5f);
    look.alpha = 0.3f;
    look.size = 0.1f;
    look.life = 1.5f;
    look.speed = 0.5f;
    look.gravity = -0.7f;
    look.drag = 1.4f;
    return look;
}

ParticleLook Particles::Exhaust()
{
    // An engine's
    ParticleLook look;
    look.look = Sprite::Look::Fireball;
    look.colour = glm::vec3(0.75f);
    look.endColour = glm::vec3(0.4f);
    look.glow = 1.0f;
    look.alpha = 0.5f;
    look.size = 0.3f;
    look.endSize = 1.2f;
    look.life = 0.45f;
    look.speed = 10.0f;
    look.spread = 0.18f;
    look.gravity = 0.0f;
    look.drag = 1.5f;
    look.bounce = 0.0f;
    look.lastFrame = 0.75f;
    look.clear = 0.5f;
    return look;
}

ParticleLook Particles::SnowSpray()
{
    // Snow thrown up off the ground by something landing on it or leaving it
    ParticleLook look = Dust({0.88f, 0.91f, 0.96f}, 1.7f);
    look.alpha = 0.45f;
    look.life = 1.7f;
    look.speed = 5.0f;
    look.spread = 1.3f;
    look.gravity = 1.6f;
    look.drag = 1.8f;
    return look;
}

ParticleLook Particles::SuitVapour()
{
    ParticleLook look = Dust({0.86f, 0.9f, 0.95f}, 0.3f);
    look.alpha = 0.3f;
    look.size = 0.03f;
    look.endSize = 0.24f;
    look.life = 0.55f;
    look.speed = 2.2f;
    look.spread = 0.16f;
    look.gravity = 0.0f;
    look.drag = 2.6f;
    return look;
}

ParticleLook Particles::SuitJet()
{
    ParticleLook look;
    look.look = Sprite::Look::Soft;
    look.colour = {0.86f, 0.9f, 0.95f};
    look.endColour = look.colour;
    look.alpha = 0.24f;
    look.size = 0.022f;
    look.endSize = 0.2f;
    look.vary = 0.25f;
    look.life = 0.14f;
    look.speed = 6.0f;
    look.spread = 0.07f;
    look.gravity = 0.0f;
    look.drag = 4.0f;
    look.smear = 0.035f;
    return look;
}

ParticleLook Particles::PadGrit(const glm::vec3& ground)
{
    // Grit and dust blown off a pad (or the ground) by a ship's lift jets
    ParticleLook look = Dust(ground * 1.1f, 2.1f);
    look.alpha = 0.32f;
    look.size = 0.4f;
    look.life = 1.9f;
    look.speed = 11.0f;
    look.spread = 0.35f;
    look.gravity = -0.2f;
    look.drag = 1.7f;
    return look;
}

float Particles::Random()
{
    m_seed = m_seed * 1664525u + 1013904223u;
    return static_cast<float>(m_seed >> 8) / static_cast<float>(1u << 24);
}

Particles::Particle& Particles::Take()
{
    if (m_pool.size() < kMost)
    {
        return m_pool.emplace_back();
    }
    // The nearest its end makes way
    const auto last = std::max_element(m_pool.begin(), m_pool.end(), [](const Particle& a, const Particle& b) { return a.age * b.life < b.age * a.life; });
    *last = Particle{};
    return *last;
}

void Particles::Emit(const glm::vec3& at, const glm::vec3& direction, int count, const ParticleLook& look, float floor, const glm::vec3& carried)
{
    const bool falls = !m_weightless || !m_weightless(at);
    const bool aimed = glm::length(direction) > 0.5f;
    const glm::vec3 axis = aimed ? glm::normalize(direction) : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 side = std::abs(axis.y) < 0.9f ? glm::normalize(glm::cross(axis, glm::vec3(0.0f, 1.0f, 0.0f))) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 other = glm::cross(axis, side);
    for (int i = 0; i < count; ++i)
    {
        // A direction within the cone round the axis (or anywhere)
        const float tilt = (aimed ? look.spread : 3.14159f) * std::sqrt(Random());
        const float round = Random() * 6.2831853f;
        const glm::vec3 way = axis * std::cos(tilt) + (side * std::cos(round) + other * std::sin(round)) * std::sin(tilt);
        Particle particle;
        particle.at = at;
        particle.velocity = way * look.speed * (0.5f + Random()) + carried;
        particle.life = look.life * (0.67f + 0.66f * Random());
        particle.scale = 1.0f + look.vary * (2.0f * Random() * Random() - 0.7f);
        particle.seed = Random() * 100.0f;
        particle.floor = floor;
        particle.axis = glm::normalize(glm::vec3(Random() - 0.5f, Random() - 0.5f, Random() - 0.5f) + glm::vec3(1.0e-3f));
        particle.turned = glm::angleAxis(Random() * 6.2831853f, particle.axis);
        particle.look = look;
        if (!falls)
        {
            // No weight and no air to slow it
            particle.look.gravity = 0.0f;
            particle.look.drag *= 0.3f;
        }
        Take() = particle;
    }
}

void Particles::Lay(const glm::vec3& at, const glm::vec3& direction, float length, const ParticleLook& look)
{
    Particle particle;
    particle.at = at;
    particle.along = glm::normalize(direction);
    particle.velocity = particle.along * look.speed;
    particle.length = length;
    particle.life = look.life * (0.8f + 0.4f * Random());
    particle.seed = Random() * 100.0f;
    particle.laid = true;
    particle.look = look;
    Take() = particle;
}

void Particles::Update(float dt, const std::function<float(const glm::vec3&)>& floorUnder)
{
    for (Particle& particle : m_pool)
    {
        particle.age += dt;
        if (particle.resting)
        {
            continue;
        }
        const ParticleLook& look = particle.look;
        particle.velocity.y -= look.gravity * dt;
        particle.velocity *= std::exp(-look.drag * dt);
        particle.at += particle.velocity * dt;
        particle.turned = glm::normalize(glm::angleAxis(look.spin * dt, particle.axis) * particle.turned);
        if (particle.at.y >= particle.floor)
        {
            continue;
        }
        // Past the edge of what was under it when it was thrown
        if (floorUnder && look.spin > 1.0f)
        {
            const float under = floorUnder(glm::vec3(particle.at.x, particle.floor, particle.at.z));
            if (under < particle.floor - 0.02f)
            {
                particle.floor = under;
                continue;
            }
        }
        particle.at.y = particle.floor;
        // A drop is gone into what it lands on
        if (look.vanishOnLanding)
        {
            if (look.stains && m_stains.size() < 24)
            {
                m_stains.push_back(particle.at);
            }
            particle.age = particle.life;
            continue;
        }
        particle.velocity.y = std::abs(particle.velocity.y) * look.bounce;
        particle.velocity.x *= 0.55f;
        particle.velocity.z *= 0.55f;
        if (particle.velocity.y < 0.35f && look.spin > 1.0f)
        {
            // Come to rest, flat on it
            particle.resting = true;
            const glm::vec3 face = particle.turned * glm::vec3(0.0f, 1.0f, 0.0f);
            particle.turned = glm::rotation(face, glm::vec3(0.0f, face.y < 0.0f ? -1.0f : 1.0f, 0.0f)) * particle.turned;
            particle.at.y += 0.002f;
        }
        else
        {
            particle.axis = glm::normalize(particle.axis + glm::vec3(Random() - 0.5f, Random() - 0.5f, Random() - 0.5f));
        }
    }
    std::erase_if(m_pool, [](const Particle& particle) { return particle.age >= particle.life; });
}

void Particles::Sprites(std::vector<Sprite>& out, const std::function<glm::vec3(const glm::vec3&)>& light, const glm::vec3& eye) const
{
    for (const Particle& particle : m_pool)
    {
        const ParticleLook& look = particle.look;
        const float t = particle.age / particle.life;
        Sprite sprite;
        sprite.look = look.look;
        sprite.at = particle.at;
        sprite.seed = particle.seed;
        sprite.clear = look.clear;
        sprite.frame = glm::mix(look.firstFrame, look.lastFrame, t);
        const bool thrown = look.look == Sprite::Look::Puff || look.look == Sprite::Look::Fireball;
        // Thrown out quickly, then hardly growing
        sprite.size = glm::mix(look.size, look.endSize, thrown ? 1.0f - std::exp(-4.0f * t) : t) * particle.scale;
        const glm::vec3 colour = glm::mix(look.colour, look.endColour, t);
        sprite.colour = look.glow > 0.0f ? colour * (look.glow * (look.look == Sprite::Look::Spark ? (1.0f - t) * (1.0f - t) : 1.0f)) : colour * light(particle.at);
        sprite.alpha = look.alpha * (thrown ? glm::smoothstep(0.0f, 0.06f, t) * (1.0f - t) : look.look == Sprite::Look::Soft && look.smear > 0.0f ? (1.0f - t) * (1.0f - t) : 1.0f - glm::smoothstep(0.85f, 1.0f, t));
        const float speed = glm::length(particle.velocity);
        if (particle.laid)
        {
            // Shooting out to its length
            sprite.along = particle.along;
            sprite.length = particle.length * (0.35f + 0.65f * (1.0f - std::exp(-7.0f * t)));
            sprite.size = sprite.length;
            sprite.at += particle.along * (sprite.length * 0.38f);
        }
        else if (look.smear > 0.0f && speed > 0.2f)
        {
            sprite.along = particle.velocity / speed;
            sprite.length = std::max(speed * look.smear, sprite.size);
        }
        else if (look.look == Sprite::Look::Glass || look.look == Sprite::Look::Chip)
        {
            sprite.across = particle.turned * glm::vec3(1.0f, 0.0f, 0.0f);
            sprite.along = particle.turned * glm::vec3(0.0f, 0.0f, 1.0f);
            sprite.length = sprite.size * (0.7f + 0.6f * glm::fract(particle.seed));
            if (look.look == Sprite::Look::Glass)
            {
                // What it throws back as it turns through the light
                const glm::vec3 face = particle.turned * glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 half = glm::normalize(glm::normalize(eye - particle.at + glm::vec3(1.0e-4f)) + glm::vec3(0.3f, 0.9f, 0.2f));
                sprite.glow = (particle.resting ? 0.25f : 5.0f) * std::pow(std::abs(glm::dot(face, half)), 24.0f);
            }
        }
        else if (thrown)
        {
            sprite.turn = particle.seed + particle.age * look.spin * (particle.seed > 50.0f ? 1.0f : -1.0f);
        }
        out.push_back(sprite);
    }
}

void Particles::Clear()
{
    m_pool.clear();
    m_stains.clear();
}

std::vector<glm::vec3> Particles::TakeStains()
{
    return std::exchange(m_stains, {});
}

} // namespace pred
