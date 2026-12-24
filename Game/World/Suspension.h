#pragma once

#include <algorithm>
#include <cmath>

namespace pred
{
// Landing legs that take a vehicle's weight: they touch while it is still coming down, give under it, and settle
struct Suspension
{
    float travel = 0.16f;    // how far the legs reach down with no weight on them
    float stiffness = 8.0f;  // how quickly it comes back up
    float damping = 0.4f;
    float give = 0.7f;       // how much of the drop goes into it

    float sag = 0.0f;        // how far the body is over (+) or under (-) where it stands
    float speed = 0.0f;
    float reach = 0.0f;      // how far the feet are out past where they stand

    // `height` is the body over where it stands. Returns `sag`
    float Step(float height, float dt)
    {
        if (dt > 0.0f)
        {
            if (m_known)
            {
                const float rate = std::clamp((m_height - height) / dt, 0.0f, 3.0f);
                m_falling = std::max(m_falling * std::exp(-1.5f * dt), rate);
            }
            m_known = true;
            m_height = height;
        }
        const bool free = height > travel || height < -0.75f * travel;
        if (free)
        {
            m_down = false;
            sag *= std::exp(-5.0f * dt);
            speed = 0.0f;
            reach += (travel - reach) * (1.0f - std::exp(-6.0f * dt));
            return sag;
        }
        if (!m_down && height < 0.02f)
        {
            m_down = true;
            speed -= std::clamp(0.35f + m_falling * 0.5f, 0.35f, 1.1f) * give;
        }
        // In small steps
        for (float left = std::min(dt, 0.1f); left > 0.0f; left -= 0.01f)
        {
            const float step = std::min(left, 0.01f);
            speed += (-stiffness * stiffness * sag - 2.0f * damping * stiffness * speed) * step;
            sag += speed * step;
        }
        sag = std::clamp(sag, -0.75f * travel, travel);
        reach = std::clamp(height + sag, -0.75f * travel, travel);
        return sag;
    }
    bool Moving() const { return std::abs(sag) > 5.0e-4f || std::abs(speed) > 5.0e-3f; }

private:
    float m_height = 0.0f;
    float m_falling = 0.0f;
    bool m_known = false;
    bool m_down = true;
};
} // namespace pred
