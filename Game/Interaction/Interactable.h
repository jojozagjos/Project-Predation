#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Game/Items/ItemHold.h"
#include "Engine/Scene/Entity.h"

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
enum class InteractionKind : uint8_t
{
    Generic,
    Door,
    Pickup,
    HidingSpot,
    AmmoCrate,
    // The mission's
    Terminal,
    Breaker,
    Launch,
    // The deployment console aboard the ship
    Deploy,
    // The gear room's loadout locker
    Loadout,
    // The ship's helm, in the cockpit
    Helm,
    // The ship's boarding door's controls
    Hatch,
    // A lift's button
    Lift,
    // A mission device, to be brought up close and worked by hand
    Device,
    // A seat in a shuttle
    Seat,
    // A deposit on a site's ground
    Deposit,
    // A shuttle's back door's controls
    ShuttleDoor,
    // The suit locker
    SuitLocker
};

const char* InteractionKindName(InteractionKind kind);
// How a hand takes hold of one
WorkGrip GripFor(InteractionKind kind);

// Something in the world the player can look at and use
struct Interactable
{
    Entity entity;
    InteractionKind kind = InteractionKind::Generic;

    // Shown in the prompt, as "<verb> <name>", e.g. "Open Door"
    std::string verb = "Use";
    std::string name;

    // Offset from the entity's origin to the point the player actually aims at
    glm::vec3 focusOffset{0.0f};

    float range = 2.4f;
    bool enabled = true;

    // Meaning depends on the kind
    int payload = 0;

    // Worked only up close
    bool closeUp = false;

    // What of it can be pointed at, in its own frame; none when min is past max
    glm::vec3 boxMin{1.0f};
    glm::vec3 boxMax{0.0f};
    // Only by pointing right at that box, not from somewhere near it
    bool exact = false;
    // As big as a door: something small in front of it, looked at, comes first
    bool broad = false;

    // Its own parts, which the line from the eye to it may cross without its being out of reach
    std::vector<BodyHandle> own;

    // Which way it faces, when it can only be used from in front (a button on a wall)
    glm::vec3 faces{0.0f};
    bool FacedFrom(const glm::vec3& point, const glm::vec3& eye) const { return glm::dot(eye - point, faces) >= 0.0f; }
};

} // namespace pred
