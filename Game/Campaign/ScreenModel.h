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
    // `paint`: it is in one of the crew's own paints (1 to 3: SetPaints) rather than that colour.
    void Add(const MeshData& mesh, const glm::mat4& place, const glm::vec3& colour, bool lit = false, int paint = 0);
    // Which way it is to be seen from, level (a cupboard's front): kept in sight as it turns.
    void Face(const glm::vec3& out);
    // Seen always from the one side and from this far above (radians), never turning, and all of it however much is lit: to point things
    // out on (Where).
    void Still(float turn, float tip);
    // What the parts in the crew's paints are painted now.
    void SetPaints(const std::array<glm::vec3, 3>& paints) { m_paints = paints; }
    // Where a point of it is in a box this big, from the box's corner; only of one kept still. False while it is being made.
    bool Where(const glm::vec3& point, int wide, int high, float& x, float& y) const;
    // Made ready, after everything is added: simplified, and framed on what is lit (all of it, where nothing is).
    void Finish();
    // The same, everything in it added by this on the thread that makes it ready: reading a ship's model is a stutter otherwise.
    void Make(std::function<void(ScreenModel&)> add);
    bool Empty() const { return m_nothing; }
    // Whether it is being made, or has been begun to be (Make, Finish).
    bool Making() const { return m_made.valid(); }
    // Begun again: nothing drawn of it until it is painted afresh. (What was last painted is how it lay when it was last looked at: seen
    // for a moment, it then jumped round -- you, 2026-12-14.)
    void Restart() const;

    // Drawn into the box of the picture between these corners, turning about its upright as `turn` (radians) grows: all the way round,
    // or, what is lit being on one side of it, to and fro so that side is never out of sight.
    //
    // Made ready and painted on a thread of its own, the last painting finished being what is drawn: several milliseconds of work, which
    // was a stutter in the game every time a screen with one on it was redrawn. False while there is none to draw yet, the first coming.
    // `shown`: how far in it has come, 0 (nothing) to 1.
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
        float across = 1.0f; // how far from the centre the picture shows, to either side
        float tall = 1.0f;   // and up and down
        bool sided = false; // lit on one side only: turned by this much, that side is towards the eye
        float facing = 0.0f;
        bool still = false; // always seen from `facing`
        float tip = 0.32f;  // how far from above it is seen (radians)
    };
    // What it looks like from one side: the colour of each dot as a screen shows it (0 to 255), and how much of the dot it covers.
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

    std::shared_ptr<Body> m_body = std::make_shared<Body>(); // (the thread's, from Finish on)
    mutable bool m_nothing = true;
    std::array<glm::vec3, 3> m_paints{glm::vec3(0.5f), glm::vec3(0.2f), glm::vec3(0.8f)};
    mutable Painting m_painting;
    mutable std::future<void> m_made;
    mutable std::future<Painting> m_next;
    mutable bool m_stale = false; // what is being painted is from before it was begun again: not for showing
};

} // namespace pred
