#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <future>
#include <memory>
#include <vector>

namespace pred
{

struct ScreenCanvas;

// A real thing of the game's -- the suit, a ship's hull, a room's kit, an item -- shown turning on a screen (you, 2026-12-13: the
// refit's picture was a figure of boxes, the same one for every upgrade, and showed nothing of what was being bought). Its own meshes,
// made simpler once to as much as so small a picture can show, and drawn by hand into the screen's picture with a depth to each dot.
//
// Parts can be lit: what an upgrade adds, in the screen's amber, the rest of the thing it goes on drawn quietly round it. The picture
// closes in on what is lit.
class ScreenModel
{
public:
    // A mesh of it, where it stands in the thing, in a colour (linear); lit, or only what is round it.
    void Add(const MeshData& mesh, const glm::mat4& place, const glm::vec3& colour, bool lit = false);
    // Which way it is to be seen from, level (a cupboard's front): kept in sight as it turns.
    void Face(const glm::vec3& out);
    // Made ready, after everything is added: simplified, and framed on what is lit (all of it, where nothing is).
    void Finish();
    bool Empty() const { return m_nothing; }

    // Drawn into the box of the picture between these corners, turning about its upright as `turn` (radians) grows: all the way round,
    // or, what is lit being on one side of it, to and fro so that side is never out of sight.
    //
    // Made ready and painted on a thread of its own, the last painting finished being what is drawn: several milliseconds of work, which
    // was a stutter in the game every time a screen with one on it was redrawn. False while there is none to draw yet, the first coming.
    bool Draw(ScreenCanvas& canvas, int x0, int y0, int x1, int y1, float turn) const;

private:
    struct Corner
    {
        glm::vec3 position{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        glm::vec3 colour{0.5f};
        bool lit = false;
    };
    struct Body
    {
        std::vector<Corner> corners;
        std::vector<uint32_t> indices;
        glm::vec3 centre{0.0f};
        float reach = 1.0f; // how far from the centre the picture shows
        bool sided = false; // lit on one side only: turned by this much, that side is towards the eye
        float facing = 0.0f;
    };
    // What it looks like from one side: the colour of each dot as a screen shows it (0 to 255), and how much of the dot it covers.
    struct Painting
    {
        int wide = 0;
        int high = 0;
        std::vector<glm::vec4> dots;
    };
    static void Simplify(Body& body);
    static Painting Paint(const Body& body, int wide, int high, float turn);

    std::shared_ptr<Body> m_body = std::make_shared<Body>(); // (the thread's, from Finish on)
    bool m_nothing = true;
    mutable Painting m_painting;
    mutable std::future<void> m_made;
    mutable std::future<Painting> m_next;
};

} // namespace pred
