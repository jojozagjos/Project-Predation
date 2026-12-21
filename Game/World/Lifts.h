#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/FacilityMap.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
class InteractionSystem;
class MeshLibrary;

// How a lift stands
struct LiftState
{
    enum class Phase : uint8_t
    {
        Shut,    // standing at a stop, its doors shut
        Opening,
        Open,
        Closing,
        Moving   // between stops, its doors shut
    };
    Phase phase = Phase::Shut;
    int at = 0;              // the stop it is at, or leaving
    int to = 0;              // and going to, while it moves
    float doors = 0.0f;
    float hold = 0.0f;       // seconds left before they shut
    float travelled = 0.0f;  // seconds into its trip
    std::vector<int> queue;
};

namespace LiftRules
{
inline constexpr float kDoorSeconds = 1.4f; // the doors, open to shut or shut to open
inline constexpr float kHoldSeconds = 4.5f; // and stood open
inline constexpr float kSpeed = 1.5f;       // metres a second, at its fastest

enum class Pressed : uint8_t
{
    Nothing, // no power to go anywhere, or asked already
    Opened,  // its doors open where it is (or are kept open)
    Queued   // it will go there, once its doors are shut
};
// A button pressed for a stop
Pressed Press(LiftState& state, int stop, bool powered);

// How long a trip takes, and where its car's floor is now
float TripSeconds(const FacilityMap::Lift& lift, int from, int to);
float CarHeight(const FacilityMap::Lift& lift, const LiftState& state);

struct Ticked
{
    bool departed = false;
    bool arrived = false;  // it has just got there
};
// Time passing
Ticked Tick(LiftState& state, const FacilityMap::Lift& lift, float dt, bool authority, bool powered, bool blocked);

// What the host has said
void Depart(LiftState& state, int from, int to);
void OpenAt(LiftState& state, int stop);
void RestAt(LiftState& state, int stop);

} // namespace LiftRules

// A site's lifts, built
class Lifts
{
public:
    // A button's payload (InteractionKind::Lift)
    static constexpr int kOpenButton = 15;
    // The car's buttons and the landings' call buttons are told apart, for the host to find the one pressed
    static int Payload(size_t lift, int stop, bool call = false) { return static_cast<int>(lift) * 32 + (call ? 16 : 0) + stop; }
    static size_t LiftOf(int payload) { return static_cast<size_t>(payload / 32); }
    static int StopOf(int payload) { return payload % 16; }

    void Build(const std::vector<FacilityMap::Lift>& lifts, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions);
    void Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);
    // Everything moved to how each lift stands now
    void Show(Scene& scene, PhysicsWorld& physics);
    // Whether it has power (its building's)
    void SetPowered(size_t lift, bool powered) { m_lifts[lift].powered = powered; }

    size_t Count() const { return m_lifts.size(); }
    const FacilityMap::Lift& Def(size_t lift) const { return m_lifts[lift].def; }
    LiftState& State(size_t lift) { return m_lifts[lift].state; }
    const LiftState& State(size_t lift) const { return m_lifts[lift].state; }

    // Where its car's floor is, in the middle
    glm::vec3 CarFloor(size_t lift) const;
    bool InCar(size_t lift, const glm::vec3& feet) const;
    bool InDoorway(size_t lift, int stop, const glm::vec3& feet) const;
    // The middle of its doorway at a stop, at the floor
    glm::vec3 Doorway(size_t lift, int stop) const;
    // What a stop is called
    std::string StopName(size_t lift, int stop) const;
    static std::string StopNameOf(const FacilityMap::Lift& lift, int stop);
    // As its display shows it
    static std::string StopLabel(const FacilityMap::Lift& lift, int stop);

private:
    struct Part
    {
        Entity entity;
        glm::vec3 local{0.0f};
        float yaw = 0.0f;
    };
    struct Built
    {
        FacilityMap::Lift def;
        LiftState state;
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f}; // +x across its doorway, -z out through it
        std::vector<Part> car;
        std::vector<Part> buttons;             // inside the car, pressed
        std::vector<BodyHandle> carBodies;     // solid: its floor and walls
        std::vector<glm::vec3> carBodyLocal;
        std::vector<std::pair<std::vector<Part>, std::vector<Part>>> doors; // each stop's two leaves
        std::vector<BodyHandle> shut;
        std::vector<Entity> calls;                // each stop's call button
        std::vector<Entity> rings;                // and what is lit round it
        // Where the car is, lit
        std::vector<Entity> landing;
        std::vector<Entity> landingArrows;
        Part carShow;
        Part carShowArrow;
        std::vector<MeshHandle> labels; // each stop's, as it is shown
        // What of it is lit and how, to put out and light again with its power
        std::vector<std::pair<Entity, glm::vec3>> glows;
        bool powered = true;
        bool shownPowered = true;
    };
    MeshHandle m_up;
    MeshHandle m_down;

    glm::vec3 At(const Built& lift, float height, const glm::vec3& local) const;

    std::vector<Built> m_lifts;
    uint32_t m_group = 0;
};

} // namespace pred
