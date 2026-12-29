#pragma once

#include "Engine/Core/Math.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <memory>
#include <functional>
#include <vector>

namespace pred
{
class DebugDraw;
struct MeshData;

enum class BodyMotion : uint8_t
{
    Static,    // never moves
    Kinematic, // moved by code, pushes dynamic bodies
    Dynamic    // simulated
};

enum class PhysicsLayer : uint8_t
{
    Static = 0,
    Moving = 1,
    // Loose items
    Debris = 2,
    // A body gone limp
    Ragdoll = 3,
    // Where a creature can be hit
    Hitbox = 4,
    // A body gone limp, too big to be walked through
    Carcass = 5
};

struct BodyHandle
{
    static constexpr uint32_t kInvalid = 0xffffffffu;
    uint32_t id = kInvalid;

    bool IsValid() const { return id != kInvalid; }
    bool operator==(const BodyHandle& other) const = default;
};

struct RayHit
{
    bool hit = false;
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    float distance = 0.0f;
    BodyHandle body;

    explicit operator bool() const { return hit; }
};

// Rigid body physics, wrapping Jolt
class PhysicsWorld
{
public:
    struct Settings
    {
        uint32_t maxBodies = 65536;
        uint32_t maxBodyPairs = 32768;
        uint32_t maxContactConstraints = 16384;
        glm::vec3 gravity{0.0f, -9.81f, 0.0f};
        int collisionSteps = 1;
        int workerThreads = 0; // 0 = pick from hardware concurrency
    };

    struct Stats
    {
        size_t bodyCount = 0;
        size_t activeBodyCount = 0;
        double lastStepMs = 0.0;
    };

    PhysicsWorld();
    ~PhysicsWorld();
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    bool Init(const Settings& settings);
    void Shutdown();
    bool IsInitialized() const;

    void Step(float deltaSeconds);

    // Body creation
    BodyHandle CreateBox(const glm::vec3& halfExtents, const Transform& transform, BodyMotion motion,
                         float density = 1000.0f, PhysicsLayer layer = PhysicsLayer::Moving);
    BodyHandle CreateSphere(float radius, const Transform& transform, BodyMotion motion,
                            float density = 1000.0f);
    // Capsule total height is 2 * (halfHeight + radius)
    BodyHandle CreateCapsule(float halfHeight, float radius, const Transform& transform, BodyMotion motion,
                             float density = 1000.0f, PhysicsLayer layer = PhysicsLayer::Moving);
    // The tight solid round some points, in the body's own space; not valid if they are too few or flat
    BodyHandle CreateHull(const std::vector<glm::vec3>& points, const Transform& transform, BodyMotion motion,
                          float density = 1000.0f, PhysicsLayer layer = PhysicsLayer::Moving);
    // Several as one body
    BodyHandle CreateHulls(const std::vector<std::vector<glm::vec3>>& hulls, const Transform& transform, BodyMotion motion, float density, PhysicsLayer layer);

    // A joint between two bodies, in the world as they are: how the child may lie about the way the parent has for it
    struct SwingTwist
    {
        glm::vec3 pivot{0.0f};
        glm::vec3 along{0.0f, 1.0f, 0.0f};  // down the child
        glm::vec3 front{0.0f, 0.0f, 1.0f};  // square to it
        glm::vec3 restAlong{0.0f, 1.0f, 0.0f}; // and those in the middle of all it may do
        glm::vec3 restFront{0.0f, 0.0f, 1.0f};
        float aside = 0.5f; // how far off that, in radians, square to `front` and in the plane of it
        float bend = 0.5f;
        float twist = 0.3f;
        float friction = 0.0f; // newton metres
    };
    uint32_t AddSwingTwistJoint(BodyHandle parent, BodyHandle child, const SwingTwist& joint);
    void SetJointFriction(uint32_t joint, float torque);
    void RemoveJoint(uint32_t joint);
    // The pieces of one body meet one another, but for those joined and those in one another already
    void CollideTogether(const std::vector<BodyHandle>& pieces, const std::vector<std::pair<int, int>>& joined);
    // Triangle mesh, static only
    BodyHandle CreateMeshBody(const MeshData& mesh, const Transform& transform);
    // Or in two halves
    class PreparedMesh
    {
    public:
        bool Valid() const { return m_shape != nullptr; }

    private:
        friend class PhysicsWorld;
        std::shared_ptr<const void> m_shape;
        AABB m_bounds;
    };
    static PreparedMesh PrepareMesh(const MeshData& mesh);
    BodyHandle CreateMeshBody(const PreparedMesh& prepared, const Transform& transform);

    void DestroyBody(BodyHandle body);
    void DestroyAllBodies();

    // Rebuilds the broad-phase acceleration structure
    void OptimizeBroadPhase();

    // Body state
    bool IsValid(BodyHandle body) const;
    // Whether this body never moves, is moved by code, or is simulated
    BodyMotion MotionOf(BodyHandle body) const;
    Transform GetTransform(BodyHandle body) const;
    void SetTransform(BodyHandle body, const Transform& transform);
    void SetHeld(BodyHandle body, bool held);
    // Drives a kinematic body towards a transform over one step
    void MoveKinematic(BodyHandle body, const Transform& target, float deltaSeconds);
    glm::vec3 GetLinearVelocity(BodyHandle body) const;
    // Its mass in kilograms, nothing for one that does not move
    float MassOf(BodyHandle body) const;
    void SetMass(BodyHandle body, float mass);
    void SetDamping(BodyHandle body, float linear, float angular);
    void SetLinearVelocity(BodyHandle body, const glm::vec3& velocity);
    void SetAngularVelocity(BodyHandle body, const glm::vec3& velocity);
    glm::vec3 GetAngularVelocity(BodyHandle body) const;
    void AddImpulse(BodyHandle body, const glm::vec3& impulse);
    // How much it grips what it rests on
    void SetFriction(BodyHandle body, float friction);
    bool IsActive(BodyHandle body) const;
    // Everything simulated that is not at rest
    struct Moving
    {
        BodyHandle body;
        Transform at;
        glm::vec3 low{0.0f}; // all it takes up, in the world
        glm::vec3 high{0.0f};
        glm::vec3 half{0.0f}; // and in its own frame
        glm::vec3 velocity{0.0f};
        float mass = 0.0f;
        bool boxy = false;
    };
    void ActiveBodies(std::vector<Moving>& out) const;

    RayHit RayCast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance) const;
    // The same, passing straight through one body
    RayHit RayCast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                   BodyHandle ignore) const;
    // Against the level alone
    RayHit RayCastStatic(const glm::vec3& origin, const glm::vec3& direction, float maxDistance) const;

    // A pair of non-moving solids that intersect
    struct StaticOverlap
    {
        BodyHandle a;
        BodyHandle b;
        glm::vec3 position{0.0f};
        float penetration = 0.0f;
    };

    // Every static or kinematic body that penetrates another by more than `minPenetration`
    std::vector<StaticOverlap> FindStaticOverlaps(float minPenetration = 0.01f) const;
    // Pieces of one structure that are built to reach into one another
    uint32_t NewOverlapGroup();
    void SetOverlapGroup(BodyHandle body, uint32_t group);
    // A number the game keeps with a body
    void SetTag(BodyHandle body, uint32_t tag);
    uint32_t Tag(BodyHandle body) const;

    // Every triangle of every static body, in world space, three corners per triangle
    std::vector<glm::vec3> StaticTriangles() const;
    // The same as they are now, for another thread to gather
    std::function<std::vector<glm::vec3>()> StaticTrianglesLater() const;

    void DebugDraw(class DebugDraw& draw) const;
    const Stats& GetStats() const;
    void SetGravity(const glm::vec3& gravity);
    // Where nothing has any weight: low and high corners
    // but not in the boxes `except`
    void SetWeightless(std::vector<std::pair<glm::vec3, glm::vec3>> boxes, std::vector<std::pair<glm::vec3, glm::vec3>> except = {});
    // Everything loose in a box woken, and given a slow drift of its own
    void Stir(const glm::vec3& low, const glm::vec3& high, float drift);
    glm::vec3 GetGravity() const;

    void* NativePhysicsSystem() const;
    void* NativeTempAllocator() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace pred
