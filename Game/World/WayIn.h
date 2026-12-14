#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/Cinematic/Cinematic.h"
#include "Game/World/ShipLayout.h"

#include <functional>
#include <string>
#include <vector>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

namespace pred
{

// How a later kind of ship is got into: the machinery in the hole in its floor (ShipLayout::Ramp), shut it is the floor over the hole
// and the belly under it, open it is a way down to the ground. Every ship's its own (you, 2026-12-13: "make the opening for every ship
// kind of different and be very animated", "fast and not sci-fi ... industrial like practical"): what a dock or a ferry has, the better
// the ship the more there is to it.
//
//   Fold     the floor's two leaves stand up as guards, the belly's door swings aside, a stair folded in two opens out and swings
//            down, its rails rise and run out (the Lantern)
//   Level    the belly's doors part, the floor comes down on rams in one piece, its treads drop level one after another, each lit as it
//            does, and its rails swing up (the Galloway Star)
//   Gangway  a gangway swings down, a tongue slides out of it to the ground, its rails lie up out of its sides (the Long Watch)
//   Ramp     guard rails rise round the hole, warning lights turn, the great ramp goes down on its rams and three flaps slap over
//            onto the ground at its foot (the Atlas)
//
// Everything is in the ramp's own frame: the origin in the middle of the hinge at the floor's top, x across, y up, z the way down.
struct WayIn
{
    // Something to stand on or walk into, part of a piece, in the piece's frame.
    struct Solid
    {
        glm::vec3 centre{0.0f};
        glm::vec3 half{0.1f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    };
    // What moves as one.
    struct Piece
    {
        ModelAsset model;
        std::vector<Solid> solids;
        // Where it is with the way in `open` this far (0 shut to 1 down).
        std::function<CinePose(float open)> at;
        // The same, being drawn up (`shutting` 1) rather than let down (0): what drops and bounces going down is driven going up.
        CinePose At(float open, float shutting) const;
        // Whether it shows, for a light: how far open, whether it is moving, and a clock to blink by. Always, when empty.
        std::function<bool(float open, bool moving, float clock)> lit;
    };
    // Something heard as it passes a moment, opening or shutting.
    struct Cue
    {
        float open = 0.0f;
        std::string sound;
        glm::vec3 at{0.0f};
        float gain = 1.0f;
        float pitch = 1.0f;
    };

    // A floodlight under the belly either side, lighting the way down: on from when it starts to open till it is shut.
    struct Lamp
    {
        glm::vec3 at{0.0f};
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
    };

    std::vector<Piece> pieces;
    std::vector<Lamp> lamps;
    std::vector<Cue> cues;
    float seconds = 3.0f; // shut to down
    float reach = 5.0f;   // how far out along the way down its foot comes from the hinge

    // `ground` is how high the ground under it is from its hinge (below: less than nothing); `paint`, the hull's main colour.
    static WayIn Build(const ShipLayout::Ramp& ramp, float ground, const glm::vec3& paint);
};

} // namespace pred
