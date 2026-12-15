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
struct WayIn
{
    // Something to stand on or walk into, part of a piece, in the piece's frame
    struct Solid
    {
        glm::vec3 centre{0.0f};
        glm::vec3 half{0.1f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    };
    // What moves as one
    struct Piece
    {
        ModelAsset model;
        std::vector<Solid> solids;
        // Where it is with the way in `open` this far
        std::function<CinePose(float open)> at;
        // The same, being drawn up (`shutting` 1)
        CinePose At(float open, float shutting) const;
        // Whether it shows, for a light
        std::function<bool(float open, bool moving, float clock)> lit;
    };
    // Something heard as it passes a moment, opening or shutting
    struct Cue
    {
        float open = 0.0f;
        std::string sound;
        glm::vec3 at{0.0f};
        float gain = 1.0f;
        float pitch = 1.0f;
    };

    // A floodlight under the belly either side, lighting the way down
    struct Lamp
    {
        glm::vec3 at{0.0f};
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
    };

    std::vector<Piece> pieces;
    std::vector<Lamp> lamps;
    std::vector<Cue> cues;
    float seconds = 3.0f; // shut to down
    float reach = 5.0f;

    // `ground` is how high the ground under it is from its hinge
    static WayIn Build(const ShipLayout::Ramp& ramp, float ground, const glm::vec3& paint);
};

} // namespace pred
