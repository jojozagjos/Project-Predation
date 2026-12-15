#pragma once

#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
struct Environment;
class SiteMap;

// The prints left walking over soft ground
class Footprints
{
public:
    // A print at `at`, its toe the way `yaw` faces, the left foot's or the right's
    void Leave(const SiteMap& site, const glm::vec3& at, float yaw, bool left, double now, double last = kLast);
    // Takes away those older than they last
    void Update(double now);
    // All of them, for another site
    void Clear();
    // Those nearest the eye, for the ground to be drawn with (Environment::prints)
    void Gather(Environment& environment, const glm::vec3& eye, double now) const;

    size_t Count() const { return m_prints.size(); }

    static constexpr size_t kMost = 160;
    static constexpr double kLast = 150.0;

private:
    struct Print
    {
        glm::vec3 at{0.0f};
        float yaw = 0.0f;
        bool left = false;
        double made = 0.0;
        double last = kLast;
    };
    std::vector<Print> m_prints;
    uint32_t m_site = 0;
};

} // namespace pred
