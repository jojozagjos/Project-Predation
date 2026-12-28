#pragma once

#include <glm/ext/scalar_constants.hpp>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

namespace pred
{

// How a body hangs in something's hold: by the chest, its head thrown back from it
struct HeldPose
{
    glm::vec3 grip{0.0f}; // where it is held, on the front of the chest
    float yaw = 0.0f;     // the way it faces: at what has it
    float lean = 0.0f;    // back from upright, radians
    float floor = 0.0f;   // under it

    static constexpr float kDeep = 0.12f;     // of the chest in front of its middle
    static constexpr float kHipsToGrip = 0.3f;
    static constexpr float kHipsToEye = 0.75f;
    static constexpr float kEyeAhead = 0.15f;

    // Held at `grip` by something facing `ahead`: off its feet by a tall one, over on its back by a low one
    static HeldPose By(const glm::vec3& grip, const glm::vec3& ahead, float floor)
    {
        HeldPose pose;
        pose.grip = grip;
        pose.yaw = std::atan2(-ahead.x, ahead.z);
        pose.floor = floor;
        const float high = std::clamp((grip.y - floor - 0.3f) / 0.9f, 0.0f, 1.0f);
        pose.lean = glm::radians(glm::mix(76.0f, 14.0f, high));
        // Never into the floor
        const float hips = pose.Hips().y - floor;
        pose.grip.y += std::max(0.16f - hips, 0.0f);
        return pose;
    }

    glm::vec3 Facing() const { return {std::sin(yaw), 0.0f, -std::cos(yaw)}; }
    glm::vec3 Right() const { return {std::cos(yaw), 0.0f, std::sin(yaw)}; }
    glm::vec3 Up() const { return glm::vec3(0.0f, std::cos(lean), 0.0f) - Facing() * std::sin(lean); }
    glm::vec3 Front() const { return Facing() * std::cos(lean) + glm::vec3(0.0f, std::sin(lean), 0.0f); }
    glm::vec3 Hips() const { return grip - Front() * kDeep - Up() * kHipsToGrip; }
    glm::vec3 Eye() const { return Hips() + Up() * kHipsToEye + Front() * kEyeAhead; }
};

// Taken hold of and let go of over a moment, and following what has it
class HeldFollow
{
public:
    void Update(const std::optional<HeldPose>& now, float dt)
    {
        if (now.has_value())
        {
            const float follow = m_in > 0.0f ? 1.0f : 0.0f;
            const auto ease = [&](float rate) { return follow > 0.0f ? 1.0f - std::exp(-rate * dt) : 1.0f; };
            m_pose.grip += (now->grip - m_pose.grip) * (glm::distance(now->grip, m_pose.grip) > 3.0f ? 1.0f : ease(16.0f));
            m_pose.yaw += std::remainder(now->yaw - m_pose.yaw, glm::two_pi<float>()) * ease(9.0f);
            m_pose.lean += (now->lean - m_pose.lean) * ease(6.0f);
            m_pose.floor = now->floor;
        }
        m_held = now.has_value();
        m_in = std::clamp(m_in + (m_held ? dt : -dt) / 0.3f, 0.0f, 1.0f);
    }
    bool Held() const { return m_held; }
    const HeldPose& Pose() const { return m_pose; }
    // The eye, from where it would be on its feet
    glm::vec3 Eye(const glm::vec3& standing) const { return m_in > 0.0f ? glm::mix(standing, m_pose.Eye(), glm::smoothstep(0.0f, 1.0f, m_in)) : standing; }

private:
    HeldPose m_pose;
    bool m_held = false;
    float m_in = 0.0f;
};

} // namespace pred
