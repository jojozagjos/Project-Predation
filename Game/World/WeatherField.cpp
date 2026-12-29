#include "Game/World/WeatherField.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
// How far is seen in each kind, in a little of it and in the most
struct Thickness
{
    float closest;
    float share;
};
constexpr float kClear = 4500.0f;

Thickness ThicknessOf(Weather::Kind kind)
{
    switch (kind)
    {
    case Weather::Kind::Dust:
        return {45.0f, 1.0f};
    case Weather::Kind::Snow:
        return {70.0f, 1.0f};
    case Weather::Kind::Ash:
        return {90.0f, 0.93f};
    default:
        return {900.0f, 1.0f};
    }
}

float ThickAt(Weather::Kind kind, float amount)
{
    const Thickness t = ThicknessOf(kind);
    const float heavy = std::pow(std::clamp(amount, 0.0f, 1.0f), 0.8f) * t.share;
    return amount <= 0.001f ? 0.0f : 3.0f / t.closest * std::exp(-(1.0f - heavy) * std::log(kClear / t.closest));
}
} // namespace

void WeatherField::Lay(const glm::vec3& middle, const glm::vec2& way, double clock, const std::function<float(double)>& amountAt)
{
    m_laid = true;
    m_middle = middle;
    m_way = way;
    m_clock = clock;
    // Each cell always the same stretch of the weather, however far it has come
    constexpr double kEach = kCell / kSpeed;
    const double first = std::floor((clock - kDownwind / kSpeed) / kEach);
    m_at = static_cast<float>(clock / kEach - first);
    for (int k = 0; k < kCells; ++k)
    {
        m_amounts[static_cast<size_t>(k)] = amountAt((first + k) * kEach);
    }
}

double WeatherField::ClockAt(const glm::vec3& at, const glm::vec3& middle, const glm::vec2& way, double clock)
{
    return clock - static_cast<double>((at.x - middle.x) * way.x + (at.z - middle.z) * way.y) / kSpeed;
}

float WeatherField::Along(float metres) const
{
    const float i = std::clamp(m_at - metres / kCell, 0.0f, static_cast<float>(kCells) - 1.001f);
    const auto k = static_cast<size_t>(i);
    return glm::mix(m_amounts[k], m_amounts[k + 1], i - static_cast<float>(k));
}

float WeatherField::At(const glm::vec3& at) const
{
    return m_laid ? Along((at.x - m_middle.x) * m_way.x + (at.z - m_middle.z) * m_way.y) : 0.0f;
}

float WeatherField::Coming(const glm::vec3& at, float seconds) const
{
    float most = 0.0f;
    for (float s = 0.0f; m_laid && s <= seconds; s += 4.0f)
    {
        most = std::max(most, At(at - glm::vec3(m_way.x, 0.0f, m_way.y) * (s * kSpeed)) * (1.0f - s / std::max(seconds, 1.0f)));
    }
    return most;
}

float WeatherField::Most() const
{
    return m_laid ? *std::max_element(m_amounts.begin(), m_amounts.end()) : 0.0f;
}

float WeatherField::Apart(float here) const
{
    return m_laid ? glm::smoothstep(0.02f, 0.2f, Most() - here) : 0.0f;
}

void WeatherField::Settle(float amount, float dt)
{
    if (!m_laid)
    {
        return;
    }
    m_clock += static_cast<double>(dt);
    m_at += dt * kSpeed / kCell;
    bool even = true;
    for (float& each : m_amounts)
    {
        const float step = dt / 25.0f;
        each = each > amount ? std::max(each - step, amount) : std::min(each + step, amount);
        even = even && each == amount;
    }
    m_laid = !even;
}

float WeatherField::Through(const glm::vec3& eye, const glm::vec3& at, Weather::Kind kind, float here) const
{
    if (!m_laid)
    {
        return 1.0f;
    }
    constexpr int kSteps = 6;
    const float each = glm::distance(eye, at) / kSteps;
    const float drawn = ThickAt(kind, here);
    float thick = 0.0f;
    for (int i = 0; i < kSteps; ++i)
    {
        thick += std::max(ThickAt(kind, At(glm::mix(eye, at, (static_cast<float>(i) + 0.5f) / kSteps))) - drawn, 0.0f) * each;
    }
    return std::exp(-thick);
}

PostProcess::Storm WeatherField::Drawn(Weather::Kind kind, float here) const
{
    PostProcess::Storm storm;
    storm.on = Uneven(here);
    if (!storm.on)
    {
        return storm;
    }
    for (int k = 0; k < kCells; ++k)
    {
        storm.amounts[static_cast<size_t>(k / 4)][k % 4] = m_amounts[static_cast<size_t>(k)];
    }
    storm.way = {m_way.x, m_way.y, m_at, kCell};
    // Its billows repeat every sixteen kilometres
    storm.middle = {m_middle.x, m_middle.y - 6.0f, m_middle.z, static_cast<float>(std::fmod(m_clock * kSpeed, 16384.0))};
    storm.rolled = static_cast<float>(std::fmod(m_clock * 5.0, 16384.0));
    const Thickness t = ThicknessOf(kind);
    // Come up out of nothing, never all at once
    storm.thick = {3.0f / t.closest * Apart(here), std::log(kClear / t.closest), t.share, ThickAt(kind, here) * Apart(here)};
    switch (kind)
    {
    case Weather::Kind::Dust:
        storm.body = {330.0f, 0.95f, 190.0f, 0.0f};
        storm.creases = 1.0f;
        break;
    case Weather::Kind::Snow:
        storm.body = {420.0f, 0.8f, 260.0f, 0.0f};
        storm.creases = 0.55f;
        break;
    case Weather::Kind::Ash:
        storm.body = {620.0f, 0.9f, 320.0f, 0.0f};
        storm.creases = 0.9f;
        break;
    default:
        storm.body = {1100.0f, 0.0f, 340.0f, 1.0f};
        // Its dark cloud, until that is what is overhead
        storm.creases = std::clamp((Most() - here) * 2.5f, 0.0f, 1.0f);
        break;
    }
    return storm;
}

} // namespace pred
