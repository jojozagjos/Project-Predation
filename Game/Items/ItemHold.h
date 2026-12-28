#pragma once

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

namespace pred
{
// The way a hand takes hold of a thing
enum class HoldGrip
{
    Fist, // closed round something upright
    Edge, // fingers behind a flat thing and the thumb in front, at its right edge
    Side  // the palm against its side, the fingers under it
};

// Where a thing is carried and how it is held
struct ItemHold
{
    // In the item's own frame, from where the hand is usually carried
    glm::vec3 offset{0.0f};
    glm::vec3 rotation{0.0f}; // euler degrees, X then Y then Z
    glm::vec3 hand{0.0f};
    glm::vec3 size{0.1f};
    // Where along it the hand takes hold, in the item's frame
    glm::vec3 at{0.0f};
    // The same for the left hand, on what takes both
    std::optional<glm::vec3> support;
    HoldGrip grip = HoldGrip::Side;
};

// How a hand works it: finger and thumb, closed round it, one finger on it, or flat to its side
enum class WorkGrip : uint8_t
{
    Pinch,
    Fist,
    Point,
    Side
};

// How a held thing is at one moment of being used
struct ItemPose
{
    // From where it is carried: right, up and forward, and turned about those
    glm::vec3 offset{0.0f};
    glm::vec3 turn{0.0f};
    bool shown = true;
    // Its moving pieces, in the item's own frame
    struct Piece
    {
        std::string name;
        glm::vec3 offset{0.0f};
        glm::vec3 turn{0.0f};
        bool shown = true;
    };
    std::vector<Piece> pieces;
    // The left hand: how far it has come from wherever it was, and the point on the item its fingers are at
    float left = 0.0f;
    glm::vec3 leftAt{0.0f};
    WorkGrip leftGrip = WorkGrip::Pinch;
    // Which move it is a moment of, or none
    const void* move = nullptr;
};
// Part of the way from one to another
ItemPose BlendPoses(const ItemPose& from, const ItemPose& to, float share);
} // namespace pred
