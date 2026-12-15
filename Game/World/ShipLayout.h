#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/Player/PlayerTypes.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{
// A later ship's rooms, read from its fittings' model
struct ShipLayout
{
    static constexpr float kDeckStep = 3.0f;  // floor to floor
    static constexpr float kWall = 0.25f;     // how thick a wall is, outside a room's face
    static constexpr float kCell = 0.05f;     // the grid the rooms are laid out on
    static constexpr int kMaxDecks = 5;
    static constexpr int kMaxLegs = 8;

    struct Room
    {
        std::string name;
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        bool bay = false;
        // The decks it is on
        int low = 0;
        int high = 0;
    };
    // A box in the ship's frame, square to it
    struct Box
    {
        std::string name;
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
    };
    struct Flight
    {
        glm::vec3 foot{0.0f}; // the front of its bottom step, at the floor
        float yaw = 0.0f;     // radians about up
        int steps = 15;
        float width = 1.0f;
        float rise = kDeckStep;
        float run = 3.75f;
    };
    struct Wall
    {
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        bool bay = false;
    };
    struct Slab
    {
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        bool floor = true; // or a ceiling
        bool bay = false;
    };

    std::vector<Room> rooms;
    std::vector<Box> doors;
    std::vector<Box> windows;
    std::vector<Box> wells;
    std::vector<Flight> flights;
    std::vector<Ladder> ladders; // in the ship's frame
    // A ramp: the hole it lies in shut (its top the floor's), the middle of its hinge along the uphill end
    struct Ramp
    {
        enum class Style : uint8_t
        {
            Ramp,
            Fold,
            Level,
            Gangway
        };
        Style style = Style::Ramp;
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        glm::vec3 hinge{0.0f};
        glm::vec3 down{0.0f, 0.0f, 1.0f}; // flat and unit length
        float width = 2.0f;
        float length = 5.0f;
    };
    std::vector<Ramp> ramps;
    // A lift: the middle of its shaft at its lowest floor, out through its doors
    struct Shaft
    {
        glm::vec3 centre{0.0f};
        glm::vec3 out{0.0f, 0.0f, 1.0f};
        int low = 0;
        int high = 0;
    };
    std::vector<Shaft> shafts;
    static constexpr float kShaftHalf = 1.4f;
    std::vector<glm::vec2> legs;
    // How much stouter its gear is than the starter's, for its size
    float gearScale = 1.0f;

    static ShipLayout Read(const ModelAsset& interior);

    static float DeckFloor(int deck) { return kDeckStep * static_cast<float>(deck); }
    // The deck a height is on
    static int DeckOf(float y);

    // The walls round and between the rooms, deck by deck
    std::vector<Wall> Walls() const;
    // The floors and the ceilings, but where a well goes through them
    std::vector<Slab> Slabs() const;
    // Whether a point is in a room
    bool Inside(const glm::vec3& point) const;
    // The rooms on a deck, as rectangles (x0, z0, x1, z1)
    std::vector<glm::vec4> Plan(int deck) const;
    // The room a point is in, or null
    const Room* RoomAt(const glm::vec3& point) const;
};

} // namespace pred
