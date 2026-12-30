#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

namespace pred
{

// How a burst of particles looks and moves
struct ParticleLook
{
    Sprite::Look look = Sprite::Look::Chip;
    glm::vec3 colour{1.0f};    // lit where it is, or its own light when it glows
    glm::vec3 endColour{1.0f};
    float glow = 0.0f;         // how bright it burns, at the start; nought is lit by what is about it
    float alpha = 1.0f;
    float size = 0.03f;
    float endSize = 0.01f;
    float vary = 0.4f;         // how much one may differ in size from another
    float life = 0.4f;         // seconds, give or take a third
    float speed = 4.0f;        // metres a second, give or take a half
    float spread = 0.6f;       // radians either side of the direction
    float gravity = 9.8f;
    float drag = 1.0f;
    float bounce = 0.3f;       // off the floor it meets
    float smear = 0.0f;        // seconds of its flight seen at once, drawn out along it
    float spin = 0.0f;         // radians a second
    float clear = 0.0f;        // Sprite::clear
    float firstFrame = 0.0f;   // over its life, through its look
    float lastFrame = 1.0f;
    bool vanishOnLanding = false;
    // Of a drop that marks what it lands on
    bool stains = false;
};

// Sparks, chips, dust, drops
class Particles
{
public:
    // A burst of `count`, from `at`, about `direction`
    void Emit(const glm::vec3& at, const glm::vec3& direction, int count, const ParticleLook& look, float floor = -1.0e9f, const glm::vec3& carried = glm::vec3(0.0f));
    // One laid along its direction, its foot at `at`
    void Lay(const glm::vec3& at, const glm::vec3& direction, float length, const ParticleLook& look);
    // `floorUnder`: how high the ground is under a point, for what falls past the edge of something
    void Update(float dt, const std::function<float(const glm::vec3&)>& floorUnder = {});
    void Sprites(std::vector<Sprite>& out, const std::function<glm::vec3(const glm::vec3&)>& light, const glm::vec3& eye) const;
    void Clear();
    // Where nothing falls: asked of each burst as it is thrown
    void SetWeightless(std::function<bool(const glm::vec3&)> weightless) { m_weightless = std::move(weightless); }
    size_t Alive() const { return m_pool.size(); }
    // Where the drops that mark things landed since this was last asked
    std::vector<glm::vec3> TakeStains();

    // The looks the game uses
    static ParticleLook Sparks();
    static ParticleLook Chips(const glm::vec3& colour);
    static ParticleLook Dust(const glm::vec3& colour, float size);
    // A window's glass flying, `speed` metres a second
    static ParticleLook Glass(float speed);
    static ParticleLook GlassGrains(float speed);
    static ParticleLook Blood();
    static ParticleLook BloodDrops();
    static ParticleLook WaterDrops();
    static ParticleLook BloodMist();
    static ParticleLook Feathers(const glm::vec3& colour, float size);
    static ParticleLook GunSmoke();
    static ParticleLook FlareSparks();
    static ParticleLook FlareSmoke();
    // Acid at somebody's legs
    static ParticleLook AcidFroth();
    static ParticleLook AcidSmoke();
    static ParticleLook Exhaust();
    static ParticleLook SnowSpray();
    // Air getting out of a torn suit, freezing as it goes
    static ParticleLook SuitVapour();
    // Gas out of a suit's nozzle: a thin stream spreading as it goes
    static ParticleLook SuitJet();
    static ParticleLook PadGrit(const glm::vec3& ground);

private:
    struct Particle
    {
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        glm::quat turned{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 axis{0.0f, 1.0f, 0.0f}; // it tumbles about
        glm::vec3 along{0.0f, 1.0f, 0.0f};
        float length = 0.0f;
        float age = 0.0f;
        float life = 0.0f;
        float floor = -1.0e9f;
        float scale = 1.0f;
        float seed = 0.0f;
        bool laid = false;
        bool resting = false;
        ParticleLook look;
    };
    Particle& Take();
    float Random();
    std::function<bool(const glm::vec3&)> m_weightless;
    std::vector<Particle> m_pool;
    std::vector<glm::vec3> m_stains;
    uint32_t m_seed = 0xC0FFEEu;
};

} // namespace pred
