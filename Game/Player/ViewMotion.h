#pragma once

#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
// The head going with the hands: turned after what they do and jogged as they meet something
class ViewMotion
{
public:
    // Pitch up, yaw right and roll right, in degrees
    glm::vec3 turnTo{0.0f};
    // A push, in degrees a second
    void Kick(const glm::vec3& turn) { m_rate += turn; }
    // A push that turns the view this far at its furthest, in degrees
    void Punch(const glm::vec3& degrees) { m_rate += degrees * (kPunch / kSize); }
    void Clear() { m_turn = m_rate = m_toWas = turnTo = glm::vec3(0.0f); }

    void Update(float dt)
    {
        // A spring a little short of settling at once, carried along at the pace of what it follows so that it is never behind it
        constexpr float kStiff = 260.0f;
        constexpr float kDamp = 24.0f;
        constexpr float kPace = 60.0f;
        constexpr float kMost = 3.0f;
        const glm::vec3 to = glm::clamp(turnTo, glm::vec3(-kMost), glm::vec3(kMost));
        const glm::vec3 pace = dt > 0.0f ? glm::clamp((to - m_toWas) / dt, glm::vec3(-kPace), glm::vec3(kPace)) : glm::vec3(0.0f);
        m_toWas = to;
        for (float left = std::min(dt, 0.1f); left > 0.0f; left -= 1.0f / 120.0f)
        {
            const float step = std::min(left, 1.0f / 120.0f);
            m_rate += ((to - m_turn) * kStiff - (m_rate - pace) * kDamp) * step;
            m_turn += m_rate * step;
        }
        turnTo = glm::vec3(0.0f);
    }

    // On top of a view
    glm::mat4 On(const glm::mat4& view, float share) const
    {
        share *= kSize;
        // Never far over to a side, however hard it is pushed
        constexpr float kMostRoll = 2.0f;
        const glm::vec3 a = glm::radians(glm::vec3(m_turn.x, m_turn.y, kMostRoll * std::tanh(m_turn.z / kMostRoll)) * share);
        glm::mat4 turned = glm::rotate(glm::mat4(1.0f), a.z, glm::vec3(0.0f, 0.0f, 1.0f));
        turned = glm::rotate(turned, -a.x, glm::vec3(1.0f, 0.0f, 0.0f));
        turned = glm::rotate(turned, a.y, glm::vec3(0.0f, 1.0f, 0.0f));
        return turned * view;
    }
    const glm::vec3& Turn() const { return m_turn; }

private:
    // Felt more than seen
    static constexpr float kSize = 0.25f;
    // Degrees a second for each degree the spring lets it reach
    static constexpr float kPunch = 44.5f;
    glm::vec3 m_turn{0.0f};
    glm::vec3 m_rate{0.0f};
    glm::vec3 m_toWas{0.0f};
};
} // namespace pred
