#pragma once

#include "Engine/Core/Math.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace pred
{

class DebugDraw;
struct MeshData;

enum class BodyMotion : uint8_t
{
    Static,    // never moves; level geometry
    Kinematic, // moved by code, pushes dynamic bodies
    Dynamic    // simulated
};

// Which broad category a body belongs to. Kept deliberately small; gameplay filtering
// (bullets ignoring the shooter, creature-only volumes) layers on top later.
enum class PhysicsLayer : uint8_t
{
    Static = 0,
    Moving = 1,
    // Loose items. Falls and settles like anything else, but characters walk through it.
    Debris = 2,
    // A body gone limp: lands on the level, passes through people and through itself.
    Ragdoll = 3,
    // Where a creature can be hit. Touches nothing; only rays find it.
    Hitbox = 4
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

// Rigid body physics, wrapping Jolt.
//
// Jolt's headers are heavy and its types would otherwise spread through the codebase, so the whole
// library lives behind a pimpl and this interface speaks glm and engine types only. Swapping the
// backend, or stubbing physics out in a headless test, stays a change to one .cpp file.
class PhysicsWorld
{
public:
    struct Settings
    {
        // (Room for a mission's site, built ahead, and an outpost round the ship with its buildings' insides, at once: every static
        // piece of a building is a body of its own, and the two together came to more than 16384.)
        uint32_t maxBodies = 65536;
        uint32_t maxBodyPairs = 32768;
        uint32_t maxContactConstraints = 16384;
        glm::vec3 gravity{0.0f, -9.81f, 0.0f};
        // More collision steps means more accurate stacking at a proportional cost.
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

    // --- Body creation. Density is ignored for static bodies. -----------------------------------
    BodyHandle CreateBox(const glm::vec3& halfExtents, const Transform& transform, BodyMotion motion,
                         float density = 1000.0f, PhysicsLayer layer = PhysicsLayer::Moving);
    BodyHandle CreateSphere(float radius, const Transform& transform, BodyMotion motion,
                            float density = 1000.0f);
    // Capsule total height is 2 * (halfHeight + radius). This is the player/creature body shape.
    BodyHandle CreateCapsule(float halfHeight, float radius, const Transform& transform, BodyMotion motion,
                             float density = 1000.0f, PhysicsLayer layer = PhysicsLayer::Moving);

    // --- Joints ---------------------------------------------------------------------------------
    // A joint that lets two bodies swing about a point within a cone, and twist about an axis within a
    // range, as a shoulder, a hip or a neck does. Everything in world space, where the two bodies are
    // now: `twistAxis` runs along the child limb, `planeAxis` is square to it. Angles in radians.
    // Returns an id for RemoveJoint; destroying either body removes its joints too.
    uint32_t AddSwingTwistJoint(BodyHandle parent, BodyHandle child, const glm::vec3& pivot,
                                const glm::vec3& twistAxis, const glm::vec3& planeAxis, float normalHalfCone,
                                float planeHalfCone, float twistMin, float twistMax);
    void RemoveJoint(uint32_t joint);
    // Triangle mesh, static only. Used for level geometry that boxes cannot represent.
    BodyHandle CreateMeshBody(const MeshData& mesh, const Transform& transform);
    // Or in two halves: the shape made first -- the slow part, its search tree, on any thread and several at once (a
    // landscape in pieces) -- and the body added from it later, on the physics world's own thread.
    class PreparedMesh
    {
    public:
        bool Valid() const { return m_shape != nullptr; }

    private:
        friend class PhysicsWorld;
        std::shared_ptr<const void> m_shape; // a JPH::Shape, kept alive by its reference count
        AABB m_bounds;
    };
    static PreparedMesh PrepareMesh(const MeshData& mesh);
    BodyHandle CreateMeshBody(const PreparedMesh& prepared, const Transform& transform);

    void DestroyBody(BodyHandle body);
    void DestroyAllBodies();

    // Rebuilds the broad-phase acceleration structure. Worth calling once after bulk-adding static
    // level geometry; without it the tree stays in the order bodies happened to be created.
    void OptimizeBroadPhase();

    // --- Body state -----------------------------------------------------------------------------
    bool IsValid(BodyHandle body) const;
    // Whether this body never moves, is moved by code, or is simulated. Needed by anything that
    // leaves a mark on a body and has to know whether the mark can stay where it was put.
    BodyMotion MotionOf(BodyHandle body) const;
    Transform GetTransform(BodyHandle body) const;
    void SetTransform(BodyHandle body, const Transform& transform);
    // A moving body held where it is -- nothing pushes it, nothing drops it -- or let go again (FIX 826: markers lying in their crate).
    void SetHeld(BodyHandle body, bool held);
    // Drives a kinematic body towards a transform over one step, giving it a real velocity so it
    // pushes what it meets instead of teleporting through it. This is how doors should move.
    void MoveKinematic(BodyHandle body, const Transform& target, float deltaSeconds);
    glm::vec3 GetLinearVelocity(BodyHandle body) const;
    void SetLinearVelocity(BodyHandle body, const glm::vec3& velocity);
    void SetAngularVelocity(BodyHandle body, const glm::vec3& velocity);
    glm::vec3 GetAngularVelocity(BodyHandle body) const;
    void AddImpulse(BodyHandle body, const glm::vec3& impulse);
    // How much it grips what it rests on: 0 slides like ice, 1 holds like rubber. Bodies start at the default.
    void SetFriction(BodyHandle body, float friction);
    bool IsActive(BodyHandle body) const;

    // --- Queries --------------------------------------------------------------------------------
    // `direction` need not be normalized; `maxDistance` is measured along the normalized direction.
    RayHit RayCast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance) const;
    // The same, passing straight through one body. For looking out from inside something: a ray
    // that starts inside a solid reports hitting it at once, so a creature tracing its sight lines
    // from its own eyes would otherwise see nothing but itself.
    RayHit RayCast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                   BodyHandle ignore) const;
    // Against the level alone: never anything that moves, lies loose, or is a creature. For where feet go.
    RayHit RayCastStatic(const glm::vec3& origin, const glm::vec3& direction, float maxDistance) const;

    // A pair of non-moving solids that intersect. Level geometry built out of overlapping pieces
    // looks wrong from the inside and can shove or trap the player, so the build checks itself
    // rather than relying on somebody noticing while they walk past.
    struct StaticOverlap
    {
        BodyHandle a;
        BodyHandle b;
        glm::vec3 position{0.0f}; // a point inside the intersection, for reporting
        float penetration = 0.0f; // metres, along the shallowest separating direction
    };

    // Every static or kinematic body that penetrates another by more than `minPenetration`.
    // Triangle-mesh pairs are not reported: Jolt has no mesh-against-mesh collision, so stairs and
    // ramps are only tested against convex shapes. Bodies merely touching are not a penetration.
    std::vector<StaticOverlap> FindStaticOverlaps(float minPenetration = 0.01f) const;
    // Pieces of one structure that are built to reach into one another -- a building's walls a hair into its
    // floors and ceilings, so no line of light shows where they meet, and round a stairwell right through
    // them -- go in one group, and FindStaticOverlaps says nothing of two bodies of the same group. Anything
    // else, put inside one of them, is still reported. A new group per structure; 0 is none.
    uint32_t NewOverlapGroup();
    void SetOverlapGroup(BodyHandle body, uint32_t group);
    // A number the game keeps with a body -- what it is made of, say, for the sound of a step on it. Nought for none.
    void SetTag(BodyHandle body, uint32_t tag);
    uint32_t Tag(BodyHandle body) const;

    // Every triangle of every static body, in world space, three corners per triangle.
    //
    // What navigation is built from. Taken from the physics world rather than from the drawn meshes
    // or from the level description, because the physics world is what a creature actually walks on
    // and collides with: built from anything else, the map of where it can go and the shapes it
    // bumps into would be two different things that agree only until somebody changes one.
    // Kinematic and dynamic bodies are left out -- a door or a crate that moves is not somewhere to
    // plan a route across.
    std::vector<glm::vec3> StaticTriangles() const;

    // --- Debug ----------------------------------------------------------------------------------
    void DebugDraw(class DebugDraw& draw) const;
    const Stats& GetStats() const;
    void SetGravity(const glm::vec3& gravity);
    glm::vec3 GetGravity() const;

    // --- Internal ---------------------------------------------------------------------------------
    // Handles to the underlying Jolt objects, for other physics translation units such as
    // CharacterController. Typed as void* so Jolt's headers stay out of this header; nothing outside
    // Engine/Physics should touch these.
    void* NativePhysicsSystem() const;
    void* NativeTempAllocator() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace pred
