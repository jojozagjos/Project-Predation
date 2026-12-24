#pragma once

#include "Game/Campaign/Universe.h"

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// The system map's picture of a system
class SystemMapView
{
public:
    // A body as it is drawn
    struct Drawn
    {
        int index = -1;
        glm::vec3 at{0.0f};
        float radius = 0.1f;
    };

    static constexpr float kStarRadius = 1.4f;
    // The map camera's field of view, up and down (radians)
    static constexpr float kFieldOfView = 0.75f;

    // Where a point of the system is drawn
    static glm::vec3 Place(const StarSystem& system, const glm::vec3& au);
    static float DrawnRadius(const Body& body);
    // Its star or stars as drawn, the brightest first
    struct Sun
    {
        glm::vec3 at{0.0f};
        float radius = kStarRadius;
    };
    static std::vector<Sun> Suns(const StarSystem& system, double clock);
    // Every body of a system where it is at `clock`
    static std::vector<Drawn> Layout(const StarSystem& system, double clock);
    static glm::vec3 ShipAt(const StarSystem& system, const std::vector<Drawn>& drawn, double clock, const glm::vec3& au);
    // The drawn orbit of a body as a loop of points, for drawing as lines
    static std::vector<glm::vec3> Orbit(const StarSystem& system, int body, const std::vector<Drawn>& drawn, double clock, int points);

    // The camera
    void Focus(const glm::vec3& at, float distance);
    // At once, with no easing
    void Jump(const glm::vec3& at, float distance);
    void Turn(float yaw, float pitch);
    void Zoom(float factor);
    // Slides what it looks at along the flat of the map
    void Slide(float right, float away);
    // Turns, eased, until it looks from the given direction
    void FaceFrom(const glm::vec3& direction);
    // How much of the map one pixel is across, at what it looks at, on a picture so many pixels high
    float PixelSize(float height) const;
    // How close and how far it can be from what it looks at
    void SetLimits(float nearest, float furthest);
    // Whether a zoom has been asked for past the limits, in or out
    int TakePastLimit();
    glm::vec3 FocusPoint() const { return m_focusWanted; }
    // Moves what it looks at by so much, eased
    void Shift(const glm::vec3& by) { m_focusWanted += by; }
    float Pitch() const { return m_pitch; }
    void Update(float dt);
    void SetObstacles(std::vector<glm::vec4> spheres) { m_obstacles = std::move(spheres); }
    glm::vec3 Eye() const;
    glm::mat4 View() const;
    glm::mat4 Projection(float aspect, bool homogeneousDepth) const;
    glm::vec3 Right() const;
    glm::vec3 Up() const;
    float Distance() const { return m_distance; }
    float WantedDistance() const { return m_distanceWanted; }
    // Where it is going to, as a whole
    struct Wanted
    {
        glm::vec3 focus{0.0f};
        float distance = 60.0f;
        float yaw = 0.6f;
        float pitch = 0.55f;
    };
    Wanted GetWanted() const { return {m_focusWanted, m_distanceWanted, m_yawWanted, m_pitchWanted}; }
    void SetWanted(const Wanted& wanted);
    // Which drawn body is under a point on the picture, or -1
    int Pick(const glm::vec2& point, const std::vector<Drawn>& drawn, float aspect, bool homogeneousDepth) const;
    // Where a point of the map comes on the picture
    bool OnScreen(const glm::vec3& at, float aspect, bool homogeneousDepth, glm::vec2& out) const;

private:
    glm::vec3 m_focus{0.0f};
    glm::vec3 m_focusWanted{0.0f};
    float m_distance = 60.0f;
    float m_distanceWanted = 60.0f;
    float m_yaw = 0.6f;
    float m_pitch = 0.55f;
    float m_yawWanted = 0.6f;
    float m_pitchWanted = 0.55f;
    float m_nearest = 2.0f;
    float m_furthest = 400.0f;
    int m_pastLimit = 0;
    std::vector<glm::vec4> m_obstacles;
    float m_clear = 1.0e9f;
};

} // namespace pred
