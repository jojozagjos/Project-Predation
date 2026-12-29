#pragma once

#include "Engine/Render/PostProcess.h"
#include "Game/World/Weather.h"

#include <array>
#include <functional>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace pred
{
// The weather as it lies along the wind over the land, carried by it: what is over one place now is over the next a little later
class WeatherField
{
public:
    static constexpr float kSpeed = 16.0f;       // metres a second
    static constexpr float kCell = 80.0f;        // metres
    static constexpr int kCells = 64;
    static constexpr float kDownwind = 1200.0f;  // of the middle that the first cells lie

    // `amountAt`: how much comes down at the middle at a time. `way`: the way the wind blows
    void Lay(const glm::vec3& middle, const glm::vec2& way, double clock, const std::function<float(double)>& amountAt);
    // Brought to the same everywhere over a while, still going the way it went
    void Settle(float amount, float dt);
    void Clear() { m_laid = false; }
    bool Laid() const { return m_laid; }

    // When what is over a point now was, or will be, over the middle
    static double ClockAt(const glm::vec3& at, const glm::vec3& middle, const glm::vec2& way, double clock);
    float At(const glm::vec3& at) const;
    // The most of it that gets to a point within so many seconds
    float Coming(const glm::vec3& at, float seconds) const;
    // Whether any of it stands apart from how it is at the eye
    bool Uneven(float here) const { return Apart(here) > 0.0f; }
    // The most of it anywhere
    float Most() const;
    // How much of something at one point is seen from another through it
    float Through(const glm::vec3& eye, const glm::vec3& at, Weather::Kind kind, float here) const;
    // Drawn over the land (PostProcess::Storm)
    PostProcess::Storm Drawn(Weather::Kind kind, float here) const;

private:
    float Along(float metres) const;
    float Apart(float here) const; // how much of the rest of it is drawn, 0 to 1
    bool m_laid = false;
    glm::vec3 m_middle{0.0f};
    glm::vec2 m_way{1.0f, 0.0f};
    double m_clock = 0.0;
    float m_at = 0.0f; // where along the cells the middle is
    std::array<float, kCells> m_amounts{};
};

} // namespace pred
