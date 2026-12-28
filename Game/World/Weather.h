#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

namespace pred
{
// What falls from a world's sky round whoever is looking
class Weather
{
public:
    enum class Kind : uint8_t
    {
        None,
        Snow,
        Rain,
        Dust,
        Ash
    };
    // From a weather's particles
    static Kind KindOf(const std::string& particles);
    // How much the heaviest of it hides, 0 to 1
    static float Thickens(Kind kind);
    // How far can be seen through so much of it, where it is `clear` metres without; gust 0 to 1
    static float SeenThrough(Kind kind, float amount, float clear, float gust = 0.5f);
    // How hard the wind is blowing just now, as a share of its usual (about 0.4 to 1.6)
    static float GustAt(float seconds);
    // Something that comes and goes over quarters of an hour, smoothly
    static float SpellAt(uint32_t seed, double clock);
    // How much of a world's weather is coming down at a site just now: showers of it, each with an edge
    static float ShowerAt(uint32_t seed, double clock);
    // The worst of it, coming in on the wind
    struct Front
    {
        float due = 1.0e9f;    // seconds until it is here, less than nothing once it is
        float strength = 0.0f; // how much of it is here, 0 to 1
    };
    static Front FrontAt(uint32_t seed, double clock);
    // When the next one after this gets here
    static double NextFront(uint32_t seed, double clock);
    // The light it is seen in
    struct Light
    {
        glm::vec3 light{1.0f};
        glm::vec3 fogColour{0.0f};
        float fogStart = 1.0e4f;
        float fogEnd = 2.0e4f;
        // The wearer's torch, for what falls through its beam
        glm::vec3 lampAt{0.0f};
        glm::vec3 lampForward{0.0f, 0.0f, -1.0f};
        glm::vec3 lamp{0.0f};
        float lampRange = 1.0f;
        float lampInner = 1.0f;
        float lampOuter = 0.9f;
    };

    void Update(const glm::vec3& eye, float ground, float dt, Kind kind, float intensity, const glm::vec3& tint, const glm::vec3& wind,
                const Light& light, float detail, const std::function<bool(const glm::vec3&, float)>& indoors);
    std::vector<Sprite>& Sprites() { return m_sprites; }
    // Where the surface is under a point
    void SetGround(std::function<bool(const glm::vec3&, float&)> ground) { m_groundUnder = std::move(ground); }

    // The air thick with it, as the picture is finished (PostProcess::Settings::air)
    struct Air
    {
        float thickness = 0.0f;
        glm::vec3 colour{0.0f};
        glm::vec3 drift{0.0f};
        glm::vec3 moved{0.0f}; // how far its clouds have rolled so far
        float overGround = 1.7f; // how high the eye is over the ground
    };
    const Air& AirNow() const { return m_air; }

private:
    struct Piece
    {
        glm::vec3 at{0.0f};
        float fall = 1.0f;
        float sway = 0.0f;
        float size = 0.03f;
        float height = 0.2f; // blown along the ground
        float alpha = 1.0f;
        float reach = 1.0f;  // of the box it keeps to
        bool low = false;    // blown along the ground
        float ground = kNoGround; // under it, blown along it
        bool glow = false;   // an ember
    };
    static constexpr float kNoGround = -1.0e9f;
    void Make(Kind kind, const glm::vec3& eye);
    // Dust or snow lifted off the ground and torn along it
    struct Wisp
    {
        glm::vec3 at{0.0f};
        float ground = kNoGround;
        float age = 0.0f;
        float life = 0.0f;
        float size = 1.0f;
        float turn = 0.0f;
        float turns = 0.0f;
        float frame = 0.3f;
    };
    std::vector<Wisp> m_wisps;
    void Wisps(const glm::vec3& eye, const glm::vec3& blowing, float amount, float dt, const glm::vec3& colour, const std::function<bool(const glm::vec3&, float)>& indoors,
               const std::function<glm::vec3(const glm::vec3&, const glm::vec3&)>& fogged);
    size_t m_groundTurn = 0; // whose ground is looked for next
    // A raindrop landing
    struct Splash
    {
        glm::vec3 at{0.0f};
        float age = 0.0f;
        float life = 0.2f;
        float size = 0.1f;
        float lean = 0.0f;
    };
    void Splashes(const glm::vec3& eye, float amount, float detail, float dt, const glm::vec3& colour,
                  const std::function<bool(const glm::vec3&, float)>& indoors, const std::function<glm::vec3(const glm::vec3&, const glm::vec3&)>& fogged);
    std::vector<Splash> m_splashes;
    float m_splashDue = 0.0f;
    std::function<bool(const glm::vec3&, float&)> m_groundUnder;

    Kind m_kind = Kind::None;
    std::vector<Piece> m_pieces;
    std::vector<Sprite> m_sprites;
    Air m_air;
    glm::vec3 m_airMoved{0.0f};
    float m_clock = 0.0f;
    uint32_t m_seed = 0x5A0Fu;
};

} // namespace pred
