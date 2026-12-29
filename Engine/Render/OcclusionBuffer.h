#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <vector>

namespace pred
{
struct AABB;

// What big solid boxes hide from the eye, worked out on the CPU in a small picture of how near they are
class OcclusionBuffer
{
public:
    static constexpr int kWidth = 192;
    static constexpr int kHeight = 108;

    void Begin(const glm::mat4& view, const glm::mat4& projection);
    // A box nothing can be seen through
    void Add(const glm::vec3& low, const glm::vec3& high);
    // Something seen through in one of them, after they are all in: nothing round one too small for the picture is hidden
    void Open(const glm::vec3& low, const glm::vec3& high);
    bool Empty() const { return m_faces == 0; }

    // Whether all of it is behind them. Never says so of a thing any of which might be seen.
    bool Hides(const glm::vec3& centre, float radius) const;
    bool Hides(const AABB& bounds, const glm::mat4& model) const;
    // How far ahead anything can be seen in a part of the picture (0 to 1 across and down it), or a very long way
    float Deepest(float x0, float x1, float y0, float y1) const;

private:
    void Face(const std::array<glm::vec3, 4>& corners, const glm::vec3& normal);
    bool Covered(float x0, float x1, float y0, float y1, float nearest) const;

    glm::vec3 m_eye{0.0f};
    glm::vec3 m_right{1.0f, 0.0f, 0.0f};
    glm::vec3 m_up{0.0f, 1.0f, 0.0f};
    glm::vec3 m_forward{0.0f, 0.0f, -1.0f};
    float m_wide = 1.0f; // the view's half width and height a metre ahead
    float m_tall = 1.0f;
    int m_faces = 0;
    // One over how far ahead the nearest of them is, 0 for nothing there
    std::array<float, static_cast<size_t>(kWidth) * kHeight> m_near{};
};

} // namespace pred
