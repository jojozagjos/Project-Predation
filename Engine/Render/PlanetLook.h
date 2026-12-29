#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>

namespace pred
{
// How a planet looks from space
struct PlanetLook
{
    glm::vec3 groundA{0.6f, 0.62f, 0.66f};
    glm::vec3 groundB{0.45f, 0.47f, 0.5f};
    glm::vec3 ocean{0.1f, 0.2f, 0.35f};
    float oceanAmount = 0.0f; // 0 to 1, of its surface
    float ice = 0.0f;         // 0 none, 1 covered
    float clouds = 0.0f;      // 0 none, 1 overcast
    // How stormy its weather is, 0 calm to 1 the worst
    float storms = 0.0f;
    glm::vec3 cloudColor{0.95f, 0.96f, 1.0f};
    glm::vec3 airColor{0.35f, 0.55f, 0.95f};
    float air = 0.0f; // the glow of its air at the edge, 0 none
    // How far its air stands off it, against its size
    float airHeight = 1.0f;
    bool gas = false; // banded, a gas giant
    float seed = 0.0f; // moves the pattern
    glm::vec2 rings{0.0f}; // inside and outside, in its radii
    glm::vec3 ringColor{0.7f, 0.66f, 0.6f};

    // What is blowing over parts of it now: which way out from its middle and how much, then its colour and how wide in radians
    struct Weather
    {
        glm::vec4 at{0.0f};
        glm::vec4 look{0.0f};
        bool storm = false;
    };
    static constexpr int kMostWeather = 8;
    std::array<Weather, kMostWeather> weather{};
    int weatherCount = 0;
    // Where people have lights on at night: which way out from its middle, and how bright
    static constexpr int kMostTowns = 4;
    std::array<glm::vec4, kMostTowns> towns{};

    static PlanetLook Plain(const glm::vec3& color, float air)
    {
        PlanetLook look;
        look.groundA = color;
        look.groundB = color * 0.8f;
        look.air = air;
        look.clouds = 0.35f;
        return look;
    }
};

} // namespace pred
