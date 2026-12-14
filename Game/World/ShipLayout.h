#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/Player/PlayerTypes.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{

// A later ship's rooms, read from its fittings' model (Blender, Assets/Models/Source/Ships, <kind>_interior.py) and built by the
// game (you, 2026-12-07: the engine lays out the rooms, Blender makes the models). The model marks each room, doorway, window,
// stairwell, flight of stairs and ladder with a hidden box named for what it is; from those the game works out the walls --
// round every room, between rooms that meet, with gaps where the doorways and windows are -- the floors and the ceilings, so a
// room moved in the script moves its walls with it. In the ship's frame (ShipSpec): the bow towards -z, decks every kDeckStep up.
//
//   room_<name>     a room: its floor to its ceiling, wall face to wall face ("room_bay" is the shuttle bay, two decks tall)
//   door_<name>     a doorway through a wall ("door_hatch" the boarding hatch's, "door_pressure_0/1" the bay's pressure doors)
//   window_<name>   a window: a gap in a wall with glass in it, felt and not drawn
//   well_<name>     a hole through a floor and the ceiling under it, for stairs, a ladder or a lift
//   stairs_<name>   a flight: its box from the front of its bottom step, climbing along the box's own +z, its rise its height
//   ladder_<name>   a ladder up a wall: its box's foot on the floor, its back on the wall, its own +z out to the climber
//   ramp_<name>     a way in through the first deck's floor (you, 2026-12-08: every ship its own way in): the hole the ramp lies in
//                   shut, its box's own +z the way it runs down, hinged along its uphill end
//   foldstair_<name>, levelstair_<name>, gangway_<name>
//                   the same hole with other machinery in it (you, 2026-12-08: not every ship a ramp; 2026-12-13: every ship's its
//                   own -- WayIn has what each does)
//   shaft_<name>    a lift's shaft (inside 2.8 m square) from its lowest floor to its highest ceiling, its own +z out through its
//                   doors -- a doorway at every deck it passes (Lifts builds the car and the doors)
// and sockets: leg_0..7 where each landing leg hangs, the forward half folding forward and the rest aft.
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
        // The decks it is on: its floor's, and up through every one it reaches into (the bay, two).
        int low = 0;
        int high = 0;
    };
    // A box in the ship's frame, square to it.
    struct Box
    {
        std::string name;
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
    };
    struct Flight
    {
        glm::vec3 foot{0.0f}; // the front of its bottom step, at the floor
        float yaw = 0.0f;     // radians about up: 0 climbs towards +z
        int steps = 15;
        float width = 1.0f;
        float rise = kDeckStep;
        float run = 3.75f;
    };
    // What a wall is made of: beside the bay its panels, elsewhere the rooms'.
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
    // A ramp: the hole it lies in shut (its top the floor's), the middle of its hinge along the uphill end, the way down it, how wide
    // and long it is.
    struct Ramp
    {
        enum class Style : uint8_t // (what each is and does: WayIn)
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
    // A lift: the middle of its shaft at its lowest floor, out through its doors, and the decks it stops at.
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
    // How much stouter its gear is than the starter's, for its size: its length against hers.
    float gearScale = 1.0f;

    static ShipLayout Read(const ModelAsset& interior);

    static float DeckFloor(int deck) { return kDeckStep * static_cast<float>(deck); }
    // The deck a height is on: the floor at or under it.
    static int DeckOf(float y);

    // The walls round and between the rooms, deck by deck: boxes that never overlap, with gaps where the doorways and windows are.
    std::vector<Wall> Walls() const;
    // The floors and the ceilings, but where a well goes through them (and the bay's floor doors).
    std::vector<Slab> Slabs() const;
    // Whether a point is in a room (or just under its floor, standing): aboard.
    bool Inside(const glm::vec3& point) const;
    // The rooms on a deck, as rectangles (x0, z0, x1, z1): the bay on both of its.
    std::vector<glm::vec4> Plan(int deck) const;
    // The room a point is in (the smallest that holds it), or null.
    const Room* RoomAt(const glm::vec3& point) const;
};

} // namespace pred
