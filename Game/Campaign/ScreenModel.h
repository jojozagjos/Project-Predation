#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <vector>

namespace pred
{
struct ScreenCanvas;

// A real thing of the game's
class ScreenModel
{
public:
    // A mesh of it, where it stands in the thing, in a colour (linear)
    void Add(const MeshData& mesh, const glm::mat4& place, const glm::vec3& colour, bool lit = false, int paint = 0);
    // Nothing to be built: its picture is taken elsewhere (SetShot)
    void Elsewhere();
    // The picture, square, as a card gives it back: blue, green, red and nothing
    void SetShot(int size, std::vector<uint8_t> pixels);
    // Which way it is to be seen from, level (a cupboard's front)
    void Face(const glm::vec3& out);
    // Seen always from the one side and from this far above (radians), never turning
    void Still(float turn, float tip);
    // What the parts in the crew's paints are painted now
    void SetPaints(const std::array<glm::vec3, 3>& paints) { m_paints = paints; }
    // Where a point of it is in a box this big, from the box's corner
    bool Where(const glm::vec3& point, int wide, int high, float& x, float& y) const;
    // Made ready, after everything is added
    void Finish();
    // The same, everything in it added by this on the thread that makes it ready
    void Make(std::function<void(ScreenModel&)> add);
    bool Empty() const { return m_nothing; }
    // Whether it is being made, or has been begun to be (Make, Finish)
    bool Making() const { return m_made.valid(); }
    // Begun again
    void Restart() const;

    // Drawn into the box of the picture between these corners
    bool Draw(ScreenCanvas& canvas, int x0, int y0, int x1, int y1, float turn, float shown = 1.0f) const;

private:
    struct Corner
    {
        glm::vec3 position{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        glm::vec3 colour{0.5f};
        uint8_t paint = 0;
        bool lit = false;
    };
    struct Body
    {
        std::vector<Corner> corners;
        std::vector<uint32_t> indices;
        glm::vec3 centre{0.0f};
        float across = 1.0f;
        float tall = 1.0f;   // and up and down
        bool sided = false; // lit on one side only
        float facing = 0.0f;
        bool still = false; // always seen from `facing`
        float tip = 0.32f;  // how far from above it is seen (radians)
    };
    // What it looks like from one side
    struct Painting
    {
        int wide = 0;
        int high = 0;
        std::vector<glm::vec4> dots;
    };
    static void Simplify(Body& body);
    struct View
    {
        glm::vec3 centre{0.0f};
        float c = 1.0f;
        float s = 0.0f;
        float ct = 1.0f;
        float st = 0.0f;
        float scale = 1.0f;
        glm::vec3 Turned(const glm::vec3& p) const;
    };
    static View ViewOf(const Body& body, int wide, int high, float turn);
    static Painting Paint(const Body& body, const std::array<glm::vec3, 3>& paints, int wide, int high, float turn);
    bool Ready() const;

    std::shared_ptr<Body> m_body = std::make_shared<Body>(); // The thread's, from Finish on
    mutable bool m_nothing = true;
    bool m_elsewhere = false;
    int m_shotSize = 0;
    std::vector<uint8_t> m_shot;
    std::array<glm::vec3, 3> m_paints{glm::vec3(0.5f), glm::vec3(0.2f), glm::vec3(0.8f)};
    mutable Painting m_painting;
    mutable std::future<void> m_made;
    mutable std::future<Painting> m_next;
    mutable bool m_stale = false;
};

} // namespace pred
