#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace pred
{
// What a support drone has made of itself
enum class DroneForm : uint8_t
{
    Drive, // on its wheels
    Crawl, // on its feet, holding on
    Swim,  // legs trailing, its fans out
    Leap,  // in the air
    Folded // as it is stowed
};
inline constexpr int kDroneForms = 5;

// Where each piece of a support drone is, from where its body is and what it is doing
class DroneRig
{
public:
    enum Piece
    {
        Hull,
        LidLeft,
        LidRight,
        FanLeft,
        FanRight,
        ScrewLeft,
        ScrewRight,
        Neck,
        FirstLeg // and kPerLeg of them for each leg
    };
    enum LegPiece
    {
        Hip,
        Thigh,
        Shin,
        Fork,
        Wheel,
        Toe // three
    };
    static constexpr int kLegs = 4;
    static constexpr int kToes = 3;
    static constexpr int kPerLeg = Toe + kToes;
    static constexpr int kPieces = FirstLeg + kLegs * kPerLeg;

    struct Doing
    {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        DroneForm form = DroneForm::Drive;
        bool dead = false;
        // On the tray of a dock, no wider than it
        bool perched = false;
    };

    // Straight into a form
    void Reset(const Doing& doing);
    void Update(const PhysicsWorld* physics, const Doing& doing, float dt);

    const glm::mat4& Of(int piece) const { return m_pieces[static_cast<size_t>(piece)]; }
    // How far over the body's middle the head's pivot is
    float NeckHeight() const { return m_neck; }
    // How much of it is in a form, 0 to 1
    float Share(DroneForm form) const { return m_share[static_cast<size_t>(form)]; }
    // Feet put down since last asked
    int TakeSteps();

    // The model each piece is
    static const char* ModelOf(int piece);
    // Its parts as one mesh, coloured by what each is made of
    static MeshData MeshOf(const char* model);
    // Its paint, by the picture made with it (drone.py)
    static Material Paint();

    static constexpr float kHeadForward = -0.1f;
    static constexpr float kWheelRadius = 0.05f;
    // Points round the outside of a model, for a drawing of it
    static std::vector<glm::vec3> Outline(const char* model);

private:
    void Pose(const PhysicsWorld* physics, const Doing& doing, float dt);
    void Step(const PhysicsWorld* physics, const Doing& doing, float dt);

    std::array<glm::mat4, kPieces> m_pieces{};
    std::array<float, kDroneForms> m_share{};
    float m_neck = 0.27f;
    float m_perch = 0.0f;
    float m_lids = 0.0f; // 0 shut, 1 open and the fans up
    float m_screwSpin = 0.0f;
    std::array<float, 2> m_wheelSpin{};
    // Under water, how its fans are turned and its legs drift: across, up and along
    glm::vec3 m_steer{0.0f};
    float m_kick = 0.0f;
    // What it carries up and down on its legs
    float m_ride = 0.0f;
    float m_rideSpeed = 0.0f;
    glm::vec3 m_last{0.0f};
    glm::quat m_lastRotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 m_velocity{0.0f};
    float m_turning = 0.0f;
    // Crawling, where each foot is held and where it came from
    struct Foot
    {
        glm::vec3 held{0.0f};
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        float going = -1.0f; // how far through its step, or at rest
    };
    std::array<Foot, kLegs> m_feet{};
    bool m_holding = false;
    int m_steps = 0;
    // Driving, how far each wheel hangs from where it is on the flat
    std::array<float, kLegs> m_hang{};
};

} // namespace pred
