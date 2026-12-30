#include "Engine/Physics/PhysicsWorld.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Physics/PhysicsLayers.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Mesh.h"

// Jolt.h must come before every other Jolt header
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <thread>
#include <unordered_map>
#include <utility>

namespace pred
{
namespace
{
namespace Layers
{
constexpr JPH::ObjectLayer kNonMoving = PhysicsLayers::kNonMoving;
constexpr JPH::ObjectLayer kMoving = PhysicsLayers::kMoving;
constexpr JPH::ObjectLayer kDebris = PhysicsLayers::kDebris;
constexpr JPH::ObjectLayer kRagdoll = PhysicsLayers::kRagdoll;
constexpr JPH::ObjectLayer kCarcass = PhysicsLayers::kCarcass;
constexpr JPH::ObjectLayer kHitbox = PhysicsLayers::kHitbox;
constexpr JPH::ObjectLayer kCount = PhysicsLayers::kCount;
} // namespace Layers

namespace BroadPhaseLayers
{
constexpr JPH::BroadPhaseLayer kNonMoving(PhysicsLayers::kBroadPhaseNonMoving);
constexpr JPH::BroadPhaseLayer kMoving(PhysicsLayers::kBroadPhaseMoving);
constexpr JPH::uint kCount(PhysicsLayers::kBroadPhaseCount);
} // namespace BroadPhaseLayers

class BroadPhaseLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface
{
public:
    BroadPhaseLayerInterfaceImpl()
    {
        m_objectToBroadPhase[Layers::kNonMoving] = BroadPhaseLayers::kNonMoving;
        m_objectToBroadPhase[Layers::kMoving] = BroadPhaseLayers::kMoving;
        // Debris moves, so it shares the moving broad phase
        m_objectToBroadPhase[Layers::kDebris] = BroadPhaseLayers::kMoving;
        m_objectToBroadPhase[Layers::kRagdoll] = BroadPhaseLayers::kMoving;
        m_objectToBroadPhase[Layers::kHitbox] = BroadPhaseLayers::kMoving;
        m_objectToBroadPhase[Layers::kCarcass] = BroadPhaseLayers::kMoving;
    }

    JPH::uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::kCount; }

    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
    {
        JPH_ASSERT(layer < Layers::kCount);
        return m_objectToBroadPhase[layer];
    }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override
    {
        switch (static_cast<JPH::BroadPhaseLayer::Type>(layer))
        {
        case static_cast<JPH::BroadPhaseLayer::Type>(BroadPhaseLayers::kNonMoving):
            return "NON_MOVING";
        case static_cast<JPH::BroadPhaseLayer::Type>(BroadPhaseLayers::kMoving):
            return "MOVING";
        default:
            return "INVALID";
        }
    }
#endif

private:
    JPH::BroadPhaseLayer m_objectToBroadPhase[Layers::kCount];
};

class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer layer1, JPH::BroadPhaseLayer layer2) const override
    {
        // Static things only need to be tested against moving things
        return layer1 != Layers::kNonMoving || layer2 == BroadPhaseLayers::kMoving;
    }
};

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer layer1, JPH::ObjectLayer layer2) const override
    {
        // Static geometry is never tested against itself
        if (layer1 == Layers::kNonMoving && layer2 == Layers::kNonMoving)
        {
            return false;
        }
        // A hit zone touches nothing at all
        if (layer1 == Layers::kHitbox || layer2 == Layers::kHitbox)
        {
            return false;
        }
        // One too big to be walked through stops everything
        if (layer1 == Layers::kCarcass || layer2 == Layers::kCarcass)
        {
            return true;
        }
        // A body gone limp lands on the level, on loose things and on another
        if (layer1 == Layers::kRagdoll || layer2 == Layers::kRagdoll)
        {
            const JPH::ObjectLayer other = layer1 == Layers::kRagdoll ? layer2 : layer1;
            return other != Layers::kMoving;
        }
        // Characters walk through anything lying on the floor
        if ((layer1 == Layers::kDebris && layer2 == Layers::kMoving) ||
            (layer1 == Layers::kMoving && layer2 == Layers::kDebris))
        {
            return false;
        }
        return true;
    }
};

// Conversions
JPH::Vec3 ToJolt(const glm::vec3& v)
{
    return JPH::Vec3(v.x, v.y, v.z);
}

JPH::RVec3 ToJoltR(const glm::vec3& v)
{
    return JPH::RVec3(v.x, v.y, v.z);
}

glm::vec3 FromJolt(JPH::Vec3Arg v)
{
    return glm::vec3(v.GetX(), v.GetY(), v.GetZ());
}

glm::vec3 FromJoltR(JPH::RVec3Arg v)
{
    return glm::vec3(static_cast<float>(v.GetX()), static_cast<float>(v.GetY()), static_cast<float>(v.GetZ()));
}

JPH::Quat ToJolt(const glm::quat& q)
{
    return JPH::Quat(q.x, q.y, q.z, q.w);
}

glm::quat FromJolt(JPH::QuatArg q)
{
    return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ()); // glm takes (w, x, y, z)
}

JPH::EMotionType ToJoltMotion(BodyMotion motion)
{
    switch (motion)
    {
    case BodyMotion::Static:
        return JPH::EMotionType::Static;
    case BodyMotion::Kinematic:
        return JPH::EMotionType::Kinematic;
    case BodyMotion::Dynamic:
    default:
        return JPH::EMotionType::Dynamic;
    }
}

JPH::ObjectLayer ToJoltLayer(BodyMotion motion, PhysicsLayer layer = PhysicsLayer::Moving)
{
    if (motion == BodyMotion::Static)
    {
        return Layers::kNonMoving;
    }
    switch (layer)
    {
    case PhysicsLayer::Debris:
        return Layers::kDebris;
    case PhysicsLayer::Ragdoll:
        return Layers::kRagdoll;
    case PhysicsLayer::Hitbox:
        return Layers::kHitbox;
    case PhysicsLayer::Carcass:
        return Layers::kCarcass;
    default:
        return Layers::kMoving;
    }
}

// Jolt diagnostics into our log
void JoltTrace(const char* format, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    PRED_LOG_DEBUG(Physics, "jolt: {}", buffer);
}

CVar<bool> cv_breakOnPhysicsAssert{"physics.break_on_assert", false,
                                   "Break into the debugger when Jolt reports a failed assertion"};

#ifdef JPH_ENABLE_ASSERTS
bool JoltAssertFailed(const char* expression, const char* message, const char* file, JPH::uint line)
{
    PRED_LOG_ERROR(Physics, "jolt assert: {}:{}: ({}) {}", file != nullptr ? file : "?", line, expression,
                   message != nullptr ? message : "");
    return cv_breakOnPhysicsAssert.Get();
}
#endif

// Jolt's factory and type registry are process-global
int g_joltRefCount = 0;

void AcquireJoltGlobals()
{
    if (g_joltRefCount++ > 0)
    {
        return;
    }
    JPH::RegisterDefaultAllocator();
    JPH::Trace = JoltTrace;
    JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = JoltAssertFailed;)
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
}

void ReleaseJoltGlobals()
{
    if (--g_joltRefCount > 0)
    {
        return;
    }
    g_joltRefCount = 0;
    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
}

} // namespace

struct PhysicsWorld::Impl
{
    enum class ShapeKind : uint8_t
    {
        Box,
        Sphere,
        Capsule,
        Hull,
        Mesh
    };

    struct BodyRecord
    {
        ShapeKind kind = ShapeKind::Box;
        BodyMotion motion = BodyMotion::Static;
        glm::vec3 halfExtents{0.5f};
        float radius = 0.5f;
        float halfHeight = 0.5f;
        AABB meshBounds;
        uint32_t overlapGroup = 0;
        uint32_t tag = 0;
    };
    uint32_t nextOverlapGroup = 1;
    // PhysicsWorld::SetWeightless
    std::vector<std::pair<glm::vec3, glm::vec3>> weightless;
    std::vector<std::pair<glm::vec3, glm::vec3>> weighted;
    JPH::BodyIDVector awake;
    bool Weightless(const glm::vec3& at) const
    {
        const auto in = [&](const std::vector<std::pair<glm::vec3, glm::vec3>>& boxes)
        { return std::any_of(boxes.begin(), boxes.end(), [&](const auto& box) { return glm::all(glm::greaterThanEqual(at, box.first)) && glm::all(glm::lessThanEqual(at, box.second)); }); };
        return in(weightless) && !in(weighted);
    }

    bool initialized = false;
    Settings settings;

    std::unique_ptr<JPH::PhysicsSystem> system;
    std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JPH::JobSystemThreadPool> jobSystem;

    BroadPhaseLayerInterfaceImpl broadPhaseLayers;
    ObjectVsBroadPhaseLayerFilterImpl objectVsBroadPhaseFilter;
    ObjectLayerPairFilterImpl objectLayerPairFilter;

    std::unordered_map<uint32_t, BodyRecord> records;
    // Joints by id, and which two bodies each holds
    struct JointRecord
    {
        JPH::Ref<JPH::Constraint> constraint;
        uint32_t a = 0;
        uint32_t b = 0;
    };
    std::unordered_map<uint32_t, JointRecord> joints;
    uint32_t nextJoint = 1;
    uint32_t nextLimpGroup = 1;
    void RemoveJointsOf(uint32_t body);
    Stats stats;

    JPH::BodyInterface& Bodies() { return system->GetBodyInterface(); }
    const JPH::BodyInterface& Bodies() const { return system->GetBodyInterface(); }
    BodyHandle AddBody(const JPH::ShapeRefC& shape, const Transform& transform, BodyMotion motion,
                       PhysicsLayer layer, const BodyRecord& record);
};

PhysicsWorld::PhysicsWorld() : m_impl(std::make_unique<Impl>()) {}

PhysicsWorld::~PhysicsWorld()
{
    Shutdown();
}

bool PhysicsWorld::Init(const Settings& settings)
{
    Shutdown();
    Impl& impl = *m_impl;
    impl.settings = settings;

    AcquireJoltGlobals();

    // 32 MB scratch space
    impl.tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(32 * 1024 * 1024);

    int workers = settings.workerThreads;
    if (workers <= 0)
    {
        const unsigned hardware = std::thread::hardware_concurrency();
        // Leave one core for the main thread
        workers = static_cast<int>(hardware > 2 ? hardware - 1 : 1);
    }
    workers = std::clamp(workers, 1, 16);
    impl.jobSystem = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers,
                                                               workers);

    impl.system = std::make_unique<JPH::PhysicsSystem>();
    impl.system->Init(settings.maxBodies, 0, settings.maxBodyPairs, settings.maxContactConstraints,
                      impl.broadPhaseLayers, impl.objectVsBroadPhaseFilter, impl.objectLayerPairFilter);
    impl.system->SetGravity(ToJolt(settings.gravity));
    // How far what lies on something sinks into it
    JPH::PhysicsSettings solver = impl.system->GetPhysicsSettings();
    solver.mPenetrationSlop = 0.004f;
    impl.system->SetPhysicsSettings(solver);

    impl.initialized = true;
    PRED_LOG_INFO(Physics, "Physics initialized: {} worker threads, max {} bodies, gravity {:.2f} m/s^2",
                  workers, settings.maxBodies, settings.gravity.y);
    return true;
}

void PhysicsWorld::Shutdown()
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return;
    }
    DestroyAllBodies();
    impl.system.reset();
    impl.jobSystem.reset();
    impl.tempAllocator.reset();
    impl.initialized = false;
    ReleaseJoltGlobals();
    PRED_LOG_INFO(Physics, "Physics shut down");
}

bool PhysicsWorld::IsInitialized() const
{
    return m_impl->initialized;
}

void PhysicsWorld::Step(float deltaSeconds)
{
    Impl& impl = *m_impl;
    if (!impl.initialized || deltaSeconds <= 0.0f)
    {
        return;
    }

    if (!impl.weightless.empty())
    {
        impl.system->GetActiveBodies(JPH::EBodyType::RigidBody, impl.awake);
        JPH::BodyInterface& bodies = impl.system->GetBodyInterface();
        for (const JPH::BodyID& body : impl.awake)
        {
            if (bodies.GetMotionType(body) != JPH::EMotionType::Dynamic)
            {
                continue;
            }
            const float wanted = impl.Weightless(FromJoltR(bodies.GetCenterOfMassPosition(body))) ? 0.0f : 1.0f;
            if (bodies.GetGravityFactor(body) != wanted)
            {
                bodies.SetGravityFactor(body, wanted);
            }
        }
    }
    const auto start = std::chrono::steady_clock::now();
    const JPH::EPhysicsUpdateError error = impl.system->Update(
        deltaSeconds, impl.settings.collisionSteps, impl.tempAllocator.get(), impl.jobSystem.get());
    const auto end = std::chrono::steady_clock::now();

    if (error != JPH::EPhysicsUpdateError::None)
    {
        PRED_LOG_WARN(Physics, "Physics update reported error flags {}", static_cast<int>(error));
    }

    impl.stats.lastStepMs = std::chrono::duration<double, std::milli>(end - start).count();
    impl.stats.bodyCount = impl.records.size();
    impl.stats.activeBodyCount = impl.system->GetNumActiveBodies(JPH::EBodyType::RigidBody);
}

BodyHandle PhysicsWorld::Impl::AddBody(const JPH::ShapeRefC& shape, const Transform& transform,
                                       BodyMotion motion, PhysicsLayer layer,
                                       const BodyRecord& record)
{
    JPH::BodyCreationSettings creation(shape, ToJoltR(transform.position), ToJolt(transform.rotation),
                                       ToJoltMotion(motion), ToJoltLayer(motion, layer));
    // Sensible defaults for level props
    creation.mFriction = 0.6f;
    creation.mRestitution = 0.05f;
    creation.mLinearDamping = 0.05f;
    creation.mAngularDamping = 0.1f;

    // Loose items are swept
    if (layer == PhysicsLayer::Debris && motion == BodyMotion::Dynamic)
    {
        creation.mMotionQuality = JPH::EMotionQuality::LinearCast;
    }
    // A limp body
    if ((layer == PhysicsLayer::Ragdoll || layer == PhysicsLayer::Carcass) && motion == BodyMotion::Dynamic)
    {
        creation.mMotionQuality = JPH::EMotionQuality::LinearCast;
        creation.mLinearDamping = 0.25f;
        creation.mAngularDamping = 0.6f;
        creation.mFriction = 0.9f;
        // Its joints hold
        creation.mNumVelocityStepsOverride = 16;
        creation.mNumPositionStepsOverride = 5;
    }

    const JPH::BodyID id = Bodies().CreateAndAddBody(
        creation, motion == BodyMotion::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    if (id.IsInvalid())
    {
        PRED_LOG_ERROR(Physics, "Failed to create physics body (limit {} reached?)", settings.maxBodies);
        return BodyHandle{};
    }

    records[id.GetIndexAndSequenceNumber()] = record;
    stats.bodyCount = records.size();
    return BodyHandle{id.GetIndexAndSequenceNumber()};
}

BodyHandle PhysicsWorld::CreateBox(const glm::vec3& halfExtents, const Transform& transform,
                                   BodyMotion motion, float density, PhysicsLayer layer)
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return BodyHandle{};
    }

    const glm::vec3 safeExtents = glm::max(halfExtents, glm::vec3(0.001f));
    JPH::BoxShapeSettings shapeSettings(ToJolt(safeExtents));
    shapeSettings.SetEmbedded();
    // The convex radius rounds the box corners and must fit inside it
    const float smallestExtent = std::min({safeExtents.x, safeExtents.y, safeExtents.z});
    shapeSettings.mConvexRadius = std::min(0.05f, smallestExtent * 0.5f);
    shapeSettings.SetDensity(density);

    const JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
    if (result.HasError())
    {
        PRED_LOG_ERROR(Physics, "Box shape creation failed: {}", result.GetError().c_str());
        return BodyHandle{};
    }

    Impl::BodyRecord record;
    record.kind = Impl::ShapeKind::Box;
    record.motion = motion;
    record.halfExtents = safeExtents;
    return impl.AddBody(result.Get(), transform, motion, layer, record);
}

BodyHandle PhysicsWorld::CreateSphere(float radius, const Transform& transform, BodyMotion motion,
                                      float density)
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return BodyHandle{};
    }

    const float safeRadius = std::max(radius, 0.001f);
    JPH::SphereShapeSettings shapeSettings(safeRadius);
    shapeSettings.SetEmbedded();
    shapeSettings.SetDensity(density);

    const JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
    if (result.HasError())
    {
        PRED_LOG_ERROR(Physics, "Sphere shape creation failed: {}", result.GetError().c_str());
        return BodyHandle{};
    }

    Impl::BodyRecord record;
    record.kind = Impl::ShapeKind::Sphere;
    record.motion = motion;
    record.radius = safeRadius;
    return impl.AddBody(result.Get(), transform, motion, PhysicsLayer::Moving, record);
}

BodyHandle PhysicsWorld::CreateCapsule(float halfHeight, float radius, const Transform& transform,
                                       BodyMotion motion, float density, PhysicsLayer layer)
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return BodyHandle{};
    }

    const float safeRadius = std::max(radius, 0.001f);
    const float safeHalfHeight = std::max(halfHeight, 0.001f);
    JPH::CapsuleShapeSettings shapeSettings(safeHalfHeight, safeRadius);
    shapeSettings.SetEmbedded();
    shapeSettings.SetDensity(density);

    const JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
    if (result.HasError())
    {
        PRED_LOG_ERROR(Physics, "Capsule shape creation failed: {}", result.GetError().c_str());
        return BodyHandle{};
    }

    Impl::BodyRecord record;
    record.kind = Impl::ShapeKind::Capsule;
    record.motion = motion;
    record.radius = safeRadius;
    record.halfHeight = safeHalfHeight;
    return impl.AddBody(result.Get(), transform, motion, layer, record);
}

namespace
{
// The solid round a cloud of points
JPH::ShapeRefC HullOf(const std::vector<glm::vec3>& points, float density, AABB& bounds)
{
    if (points.size() < 8)
    {
        return nullptr;
    }
    // The furthest of them each way is all it needs
    constexpr int kWays = 72;
    JPH::Array<JPH::Vec3> corners;
    std::vector<size_t> taken;
    for (int k = 0; k < kWays; ++k)
    {
        const float up = 1.0f - 2.0f * (static_cast<float>(k) + 0.5f) / static_cast<float>(kWays);
        const float flat = std::sqrt(std::max(1.0f - up * up, 0.0f));
        const float round = static_cast<float>(k) * 2.39996f;
        const glm::vec3 way{std::cos(round) * flat, up, std::sin(round) * flat};
        size_t far = 0;
        float most = -1.0e9f;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const float out = glm::dot(points[i], way);
            if (out > most)
            {
                most = out;
                far = i;
            }
        }
        if (std::find(taken.begin(), taken.end(), far) == taken.end())
        {
            taken.push_back(far);
            corners.push_back(JPH::Vec3(points[far].x, points[far].y, points[far].z));
            bounds.Expand(points[far]);
        }
    }
    JPH::ConvexHullShapeSettings shapeSettings(corners, 0.005f);
    shapeSettings.SetEmbedded();
    shapeSettings.SetDensity(density);
    const JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
    return result.HasError() ? nullptr : result.Get();
}
} // namespace

BodyHandle PhysicsWorld::CreateHull(const std::vector<glm::vec3>& points, const Transform& transform, BodyMotion motion, float density, PhysicsLayer layer)
{
    return CreateHulls({points}, transform, motion, density, layer);
}

BodyHandle PhysicsWorld::CreateHulls(const std::vector<std::vector<glm::vec3>>& hulls, const Transform& transform, BodyMotion motion, float density, PhysicsLayer layer)
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return BodyHandle{};
    }
    AABB bounds;
    std::vector<JPH::ShapeRefC> shapes;
    for (const std::vector<glm::vec3>& points : hulls)
    {
        if (JPH::ShapeRefC shape = HullOf(points, density, bounds); shape != nullptr)
        {
            shapes.push_back(shape);
        }
    }
    if (shapes.empty())
    {
        return BodyHandle{};
    }
    JPH::ShapeRefC whole = shapes.front();
    if (shapes.size() > 1)
    {
        JPH::StaticCompoundShapeSettings settings;
        settings.SetEmbedded();
        for (const JPH::ShapeRefC& shape : shapes)
        {
            settings.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), shape);
        }
        const JPH::ShapeSettings::ShapeResult result = settings.Create();
        if (result.HasError())
        {
            return BodyHandle{};
        }
        whole = result.Get();
    }
    Impl::BodyRecord record;
    record.kind = Impl::ShapeKind::Hull;
    record.motion = motion;
    record.meshBounds = bounds;
    record.halfExtents = bounds.HalfExtents();
    return impl.AddBody(whole, transform, motion, layer, record);
}

BodyHandle PhysicsWorld::CreateMeshBody(const MeshData& mesh, const Transform& transform)
{
    if (!m_impl->initialized)
    {
        return BodyHandle{};
    }
    return CreateMeshBody(PrepareMesh(mesh), transform);
}

PhysicsWorld::PreparedMesh PhysicsWorld::PrepareMesh(const MeshData& mesh)
{
    PreparedMesh prepared;
    if (mesh.vertices.empty() || mesh.indices.size() < 3)
    {
        PRED_LOG_ERROR(Physics, "Cannot build a mesh body from empty geometry");
        return prepared;
    }

    JPH::VertexList vertices;
    vertices.reserve(mesh.vertices.size());
    for (const MeshVertex& vertex : mesh.vertices)
    {
        vertices.push_back(JPH::Float3(vertex.position.x, vertex.position.y, vertex.position.z));
    }

    JPH::IndexedTriangleList triangles;
    triangles.reserve(mesh.indices.size() / 3);
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        triangles.push_back(JPH::IndexedTriangle(mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2], 0));
    }

    JPH::MeshShapeSettings shapeSettings(std::move(vertices), std::move(triangles));
    shapeSettings.SetEmbedded();

    const JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
    if (result.HasError())
    {
        PRED_LOG_ERROR(Physics, "Mesh shape creation failed: {}", result.GetError().c_str());
        return prepared;
    }
    const JPH::Shape* shape = result.Get().GetPtr();
    shape->AddRef();
    prepared.m_shape = std::shared_ptr<const void>(shape, [](const void* held) { static_cast<const JPH::Shape*>(held)->Release(); });
    prepared.m_bounds = mesh.ComputeBounds();
    return prepared;
}

BodyHandle PhysicsWorld::CreateMeshBody(const PreparedMesh& prepared, const Transform& transform)
{
    Impl& impl = *m_impl;
    if (!impl.initialized || !prepared.Valid())
    {
        return BodyHandle{};
    }
    Impl::BodyRecord record;
    record.kind = Impl::ShapeKind::Mesh;
    record.motion = BodyMotion::Static;
    record.meshBounds = prepared.m_bounds;
    // Triangle meshes have no volume
    return impl.AddBody(JPH::ShapeRefC(static_cast<const JPH::Shape*>(prepared.m_shape.get())), transform, BodyMotion::Static, PhysicsLayer::Static, record);
}

void PhysicsWorld::DestroyBody(BodyHandle body)
{
    Impl& impl = *m_impl;
    if (!impl.initialized || !body.IsValid())
    {
        return;
    }
    impl.RemoveJointsOf(body.id);
    const JPH::BodyID id(body.id);
    impl.Bodies().RemoveBody(id);
    impl.Bodies().DestroyBody(id);
    impl.records.erase(body.id);
    impl.stats.bodyCount = impl.records.size();
}

void PhysicsWorld::DestroyAllBodies()
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return;
    }
    for (auto& [jointId, joint] : impl.joints)
    {
        impl.system->RemoveConstraint(joint.constraint);
    }
    impl.joints.clear();
    for (const auto& [rawId, record] : impl.records)
    {
        const JPH::BodyID id(rawId);
        impl.Bodies().RemoveBody(id);
        impl.Bodies().DestroyBody(id);
    }
    impl.records.clear();
    impl.stats.bodyCount = 0;
}

void PhysicsWorld::Impl::RemoveJointsOf(uint32_t body)
{
    for (auto it = joints.begin(); it != joints.end();)
    {
        if (it->second.a == body || it->second.b == body)
        {
            system->RemoveConstraint(it->second.constraint);
            it = joints.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

uint32_t PhysicsWorld::AddSwingTwistJoint(BodyHandle parent, BodyHandle child, const SwingTwist& joint)
{
    Impl& impl = *m_impl;
    if (!impl.initialized || !parent.IsValid() || !child.IsValid())
    {
        return 0;
    }
    JPH::SwingTwistConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mPosition1 = settings.mPosition2 = ToJoltR(joint.pivot);
    // The plane axis has to be exactly square to the twist axis
    const auto axes = [](const glm::vec3& along, const glm::vec3& front, JPH::Vec3& twistAxis, JPH::Vec3& planeAxis)
    {
        const glm::vec3 twist = glm::normalize(along);
        glm::vec3 plane = front - twist * glm::dot(front, twist);
        plane = glm::length(plane) > 1e-4f ? glm::normalize(plane)
                                           : glm::normalize(glm::cross(twist, std::abs(twist.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
        twistAxis = ToJolt(twist);
        planeAxis = ToJolt(plane);
    };
    axes(joint.restAlong, joint.restFront, settings.mTwistAxis1, settings.mPlaneAxis1);
    axes(joint.along, joint.front, settings.mTwistAxis2, settings.mPlaneAxis2);
    settings.mNormalHalfConeAngle = joint.aside;
    settings.mPlaneHalfConeAngle = joint.bend;
    settings.mTwistMinAngle = -joint.twist;
    settings.mTwistMaxAngle = joint.twist;
    settings.mMaxFrictionTorque = joint.friction;
    JPH::TwoBodyConstraint* constraint =
        impl.Bodies().CreateConstraint(&settings, JPH::BodyID(parent.id), JPH::BodyID(child.id));
    if (constraint == nullptr)
    {
        return 0;
    }
    impl.system->AddConstraint(constraint);
    const uint32_t id = impl.nextJoint++;
    impl.joints[id] = Impl::JointRecord{constraint, parent.id, child.id};
    return id;
}

void PhysicsWorld::SetJointFriction(uint32_t joint, float torque)
{
    if (const auto found = m_impl->joints.find(joint); found != m_impl->joints.end())
    {
        static_cast<JPH::SwingTwistConstraint*>(found->second.constraint.GetPtr())->SetMaxFrictionTorque(torque);
    }
}

void PhysicsWorld::CollideTogether(const std::vector<BodyHandle>& pieces, const std::vector<std::pair<int, int>>& joined)
{
    Impl& impl = *m_impl;
    if (!impl.initialized || pieces.empty())
    {
        return;
    }
    const auto many = static_cast<JPH::uint>(pieces.size());
    JPH::Ref<JPH::GroupFilterTable> table = new JPH::GroupFilterTable(many);
    for (const auto& [a, b] : joined)
    {
        if (a >= 0 && b >= 0 && a != b)
        {
            table->DisableCollision(static_cast<JPH::uint>(a), static_cast<JPH::uint>(b));
        }
    }
    const JPH::BodyLockInterfaceLocking& bodies = impl.system->GetBodyLockInterface();
    std::vector<JPH::RefConst<JPH::Shape>> shapes(pieces.size());
    std::vector<JPH::Mat44> at(pieces.size());
    for (size_t k = 0; k < pieces.size(); ++k)
    {
        const JPH::BodyLockRead lock(bodies, JPH::BodyID(pieces[k].id));
        if (lock.Succeeded())
        {
            shapes[k] = lock.GetBody().GetShape();
            at[k] = lock.GetBody().GetCenterOfMassTransform().ToMat44();
        }
    }
    JPH::CollideShapeSettings close;
    close.mMaxSeparationDistance = 0.0f;
    const JPH::Vec3 plain = JPH::Vec3::sReplicate(1.0f);
    for (JPH::uint a = 0; a < many; ++a)
    {
        for (JPH::uint b = a + 1; b < many; ++b)
        {
            if (shapes[a] == nullptr || shapes[b] == nullptr || !table->IsCollisionEnabled(a, b))
            {
                continue;
            }
            JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> met;
            JPH::CollisionDispatch::sCollideShapeVsShape(shapes[a], shapes[b], plain, plain, at[a], at[b], JPH::SubShapeIDCreator(), JPH::SubShapeIDCreator(), close, met);
            if (met.HadHit())
            {
                table->DisableCollision(a, b);
            }
        }
    }
    const JPH::CollisionGroup::GroupID group = impl.nextLimpGroup++;
    for (JPH::uint k = 0; k < many; ++k)
    {
        if (IsValid(pieces[k]))
        {
            impl.Bodies().SetCollisionGroup(JPH::BodyID(pieces[k].id), JPH::CollisionGroup(table, group, k));
        }
    }
}

void PhysicsWorld::RemoveJoint(uint32_t joint)
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return;
    }
    if (const auto found = impl.joints.find(joint); found != impl.joints.end())
    {
        impl.system->RemoveConstraint(found->second.constraint);
        impl.joints.erase(found);
    }
}

void PhysicsWorld::OptimizeBroadPhase()
{
    if (m_impl->initialized)
    {
        m_impl->system->OptimizeBroadPhase();
    }
}

bool PhysicsWorld::IsValid(BodyHandle body) const
{
    return m_impl->initialized && body.IsValid() && m_impl->records.contains(body.id);
}

BodyMotion PhysicsWorld::MotionOf(BodyHandle body) const
{
    if (!IsValid(body))
    {
        return BodyMotion::Static;
    }
    const auto found = m_impl->records.find(body.id);
    return found == m_impl->records.end() ? BodyMotion::Static : found->second.motion;
}

Transform PhysicsWorld::GetTransform(BodyHandle body) const
{
    Transform transform;
    if (!IsValid(body))
    {
        return transform;
    }
    const JPH::BodyID id(body.id);
    JPH::RVec3 position;
    JPH::Quat rotation;
    m_impl->Bodies().GetPositionAndRotation(id, position, rotation);
    transform.position = FromJoltR(position);
    transform.rotation = FromJolt(rotation);
    return transform;
}

void PhysicsWorld::SetTransform(BodyHandle body, const Transform& transform)
{
    if (!IsValid(body))
    {
        return;
    }
    const JPH::BodyID id(body.id);
    m_impl->Bodies().SetPositionAndRotation(id, ToJoltR(transform.position), ToJolt(transform.rotation),
                                            JPH::EActivation::Activate);
}

void PhysicsWorld::SetHeld(BodyHandle body, bool held)
{
    if (!IsValid(body))
    {
        return;
    }
    const JPH::BodyID id(body.id);
    m_impl->Bodies().SetMotionType(id, held ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic,
                                   held ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
}

void PhysicsWorld::MoveKinematic(BodyHandle body, const Transform& target, float deltaSeconds)
{
    if (!IsValid(body) || deltaSeconds <= 0.0f)
    {
        return;
    }
    m_impl->Bodies().MoveKinematic(JPH::BodyID(body.id), ToJoltR(target.position),
                                   ToJolt(target.rotation), deltaSeconds);
}

glm::vec3 PhysicsWorld::GetLinearVelocity(BodyHandle body) const
{
    if (!IsValid(body))
    {
        return glm::vec3(0.0f);
    }
    return FromJolt(m_impl->Bodies().GetLinearVelocity(JPH::BodyID(body.id)));
}

float PhysicsWorld::MassOf(BodyHandle body) const
{
    if (!IsValid(body))
    {
        return 0.0f;
    }
    const JPH::BodyLockRead lock(m_impl->system->GetBodyLockInterface(), JPH::BodyID(body.id));
    if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
    {
        return 0.0f;
    }
    const float inverse = lock.GetBody().GetMotionProperties()->GetInverseMass();
    return inverse > 0.0f ? 1.0f / inverse : 0.0f;
}

void PhysicsWorld::SetMass(BodyHandle body, float mass)
{
    if (!IsValid(body) || mass <= 0.0f)
    {
        return;
    }
    const JPH::BodyLockWrite lock(m_impl->system->GetBodyLockInterface(), JPH::BodyID(body.id));
    if (lock.Succeeded() && lock.GetBody().IsDynamic())
    {
        lock.GetBody().GetMotionProperties()->ScaleToMass(mass);
    }
}

void PhysicsWorld::SetDamping(BodyHandle body, float linear, float angular)
{
    if (!IsValid(body))
    {
        return;
    }
    const JPH::BodyLockWrite lock(m_impl->system->GetBodyLockInterface(), JPH::BodyID(body.id));
    if (lock.Succeeded() && !lock.GetBody().IsStatic())
    {
        lock.GetBody().GetMotionProperties()->SetLinearDamping(linear);
        lock.GetBody().GetMotionProperties()->SetAngularDamping(angular);
    }
}

void PhysicsWorld::SetLinearVelocity(BodyHandle body, const glm::vec3& velocity)
{
    if (IsValid(body))
    {
        m_impl->Bodies().SetLinearVelocity(JPH::BodyID(body.id), ToJolt(velocity));
    }
}

void PhysicsWorld::SetAngularVelocity(BodyHandle body, const glm::vec3& velocity)
{
    if (IsValid(body))
    {
        m_impl->Bodies().SetAngularVelocity(JPH::BodyID(body.id), ToJolt(velocity));
    }
}

glm::vec3 PhysicsWorld::GetAngularVelocity(BodyHandle body) const
{
    if (!IsValid(body))
    {
        return glm::vec3(0.0f);
    }
    return FromJolt(m_impl->Bodies().GetAngularVelocity(JPH::BodyID(body.id)));
}

void PhysicsWorld::SetFriction(BodyHandle body, float friction)
{
    if (IsValid(body))
    {
        m_impl->Bodies().SetFriction(JPH::BodyID(body.id), friction);
    }
}

void PhysicsWorld::AddImpulse(BodyHandle body, const glm::vec3& impulse)
{
    if (IsValid(body))
    {
        m_impl->Bodies().AddImpulse(JPH::BodyID(body.id), ToJolt(impulse));
    }
}

bool PhysicsWorld::IsActive(BodyHandle body) const
{
    return IsValid(body) && m_impl->Bodies().IsActive(JPH::BodyID(body.id));
}

void PhysicsWorld::ActiveBodies(std::vector<Moving>& out) const
{
    out.clear();
    if (!m_impl->initialized)
    {
        return;
    }
    JPH::BodyIDVector ids;
    m_impl->system->GetActiveBodies(JPH::EBodyType::RigidBody, ids);
    for (const JPH::BodyID& id : ids)
    {
        const auto record = m_impl->records.find(id.GetIndexAndSequenceNumber());
        if (record == m_impl->records.end() || record->second.motion != BodyMotion::Dynamic)
        {
            continue;
        }
        const JPH::BodyLockRead lock(m_impl->system->GetBodyLockInterface(), id);
        if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
        {
            continue;
        }
        const JPH::Body& body = lock.GetBody();
        const JPH::AABox all = body.GetWorldSpaceBounds();
        const JPH::AABox own = body.GetShape()->GetLocalBounds();
        Moving moving;
        moving.body.id = id.GetIndexAndSequenceNumber();
        moving.at.position = FromJolt(JPH::Vec3(body.GetPosition()));
        moving.at.rotation = FromJolt(body.GetRotation());
        moving.low = FromJolt(all.mMin);
        moving.high = FromJolt(all.mMax);
        moving.half = FromJolt(own.GetExtent());
        moving.velocity = FromJolt(body.GetLinearVelocity());
        const float inverse = body.GetMotionProperties()->GetInverseMass();
        moving.mass = inverse > 0.0f ? 1.0f / inverse : 0.0f;
        moving.boxy = record->second.kind == Impl::ShapeKind::Box;
        out.push_back(moving);
    }
}

RayHit PhysicsWorld::RayCast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance) const
{
    return RayCast(origin, direction, maxDistance, BodyHandle{});
}

RayHit PhysicsWorld::RayCast(const glm::vec3& origin, const glm::vec3& direction, float maxDistance,
                             BodyHandle ignore) const
{
    RayHit hit;
    const Impl& impl = *m_impl;
    if (!impl.initialized || maxDistance <= 0.0f)
    {
        return hit;
    }

    const float length = glm::length(direction);
    if (length < 1e-6f)
    {
        return hit;
    }
    const glm::vec3 normalized = direction / length;

    const JPH::RRayCast ray(ToJoltR(origin), ToJolt(normalized * maxDistance));
    JPH::RayCastResult result;
    const JPH::IgnoreSingleBodyFilter skip(ignore.IsValid() ? JPH::BodyID(ignore.id) : JPH::BodyID());
    if (!impl.system->GetNarrowPhaseQuery().CastRay(ray, result, {}, {}, skip))
    {
        return hit;
    }

    hit.hit = true;
    hit.distance = result.mFraction * maxDistance;
    hit.position = origin + normalized * hit.distance;
    hit.body = BodyHandle{result.mBodyID.GetIndexAndSequenceNumber()};

    // The surface normal needs the body itself, which requires a read lock
    const JPH::BodyLockInterfaceLocking& lockInterface = impl.system->GetBodyLockInterface();
    const JPH::BodyLockRead lock(lockInterface, result.mBodyID);
    if (lock.Succeeded())
    {
        hit.normal = FromJolt(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, ToJoltR(hit.position)));
    }
    return hit;
}

RayHit PhysicsWorld::RayCastStatic(const glm::vec3& origin, const glm::vec3& direction, float maxDistance) const
{
    RayHit hit;
    const Impl& impl = *m_impl;
    const float length = glm::length(direction);
    if (!impl.initialized || maxDistance <= 0.0f || length < 1e-6f)
    {
        return hit;
    }
    const glm::vec3 normalized = direction / length;
    const JPH::RRayCast ray(ToJoltR(origin), ToJolt(normalized * maxDistance));
    JPH::RayCastResult result;
    const JPH::SpecifiedBroadPhaseLayerFilter broadPhase(BroadPhaseLayers::kNonMoving);
    const JPH::SpecifiedObjectLayerFilter objects(Layers::kNonMoving);
    if (!impl.system->GetNarrowPhaseQuery().CastRay(ray, result, broadPhase, objects))
    {
        return hit;
    }
    hit.hit = true;
    hit.distance = result.mFraction * maxDistance;
    hit.position = origin + normalized * hit.distance;
    hit.body = BodyHandle{result.mBodyID.GetIndexAndSequenceNumber()};
    const JPH::BodyLockRead lock(impl.system->GetBodyLockInterface(), result.mBodyID);
    if (lock.Succeeded())
    {
        hit.normal = FromJolt(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, ToJoltR(hit.position)));
    }
    return hit;
}

std::vector<glm::vec3> PhysicsWorld::StaticTriangles() const
{
    return StaticTrianglesLater()();
}

std::function<std::vector<glm::vec3>()> PhysicsWorld::StaticTrianglesLater() const
{
    // Each shape is kept by what holds it, and none is ever changed
    std::vector<JPH::TransformedShape> shapes;
    const Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return [] { return std::vector<glm::vec3>(); };
    }

    const JPH::BodyInterface& bodies = impl.system->GetBodyInterface();
    shapes.reserve(impl.records.size());
    for (const auto& [rawId, record] : impl.records)
    {
        if (record.motion == BodyMotion::Static)
        {
            shapes.push_back(bodies.GetTransformedShape(JPH::BodyID(rawId)));
        }
    }
    return [shapes = std::move(shapes)]
    {
        // Everything, however far away
        const JPH::AABox everywhere(JPH::Vec3::sReplicate(-1.0e5f), JPH::Vec3::sReplicate(1.0e5f));
        constexpr int kBatch = 256; // comfortably over Jolt's minimum request of 32
        std::vector<JPH::Float3> corners(static_cast<size_t>(kBatch) * 3);
        std::vector<glm::vec3> triangles;
        for (const JPH::TransformedShape& shape : shapes)
        {
            JPH::TransformedShape::GetTrianglesContext context;
            shape.GetTrianglesStart(context, everywhere, JPH::RVec3::sZero());
            for (;;)
            {
                const int found = shape.GetTrianglesNext(context, kBatch, corners.data());
                if (found <= 0)
                {
                    break;
                }
                for (int i = 0; i < found * 3; ++i)
                {
                    const JPH::Float3& corner = corners[static_cast<size_t>(i)];
                    triangles.emplace_back(corner.x, corner.y, corner.z);
                }
            }
        }
        return triangles;
    };
}

std::vector<PhysicsWorld::StaticOverlap> PhysicsWorld::FindStaticOverlaps(float minPenetration) const
{
    std::vector<StaticOverlap> overlaps;
    const Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return overlaps;
    }

    const auto isNonMoving = [&impl](uint32_t id) {
        const auto it = impl.records.find(id);
        return it != impl.records.end() && it->second.motion != BodyMotion::Dynamic;
    };

    JPH::CollideShapeSettings settings;
    settings.mMaxSeparationDistance = 0.0f;

    const JPH::BodyLockInterfaceLocking& lockInterface = impl.system->GetBodyLockInterface();
    // A pair of convex bodies is found from both ends
    std::vector<std::pair<uint32_t, uint32_t>> reported;

    for (const auto& [id, record] : impl.records)
    {
        // A triangle mesh cannot be the probe shape
        if (record.motion == BodyMotion::Dynamic || record.kind == Impl::ShapeKind::Mesh)
        {
            continue;
        }

        JPH::RefConst<JPH::Shape> shape;
        JPH::RMat44 centerOfMass;
        {
            const JPH::BodyLockRead lock(lockInterface, JPH::BodyID(id));
            if (!lock.Succeeded())
            {
                continue;
            }
            shape = lock.GetBody().GetShape();
            centerOfMass = lock.GetBody().GetCenterOfMassTransform();
        }

        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        impl.system->GetNarrowPhaseQuery().CollideShape(shape, JPH::Vec3::sReplicate(1.0f), centerOfMass,
                                                        settings, JPH::RVec3::sZero(), collector, {}, {},
                                                        JPH::IgnoreSingleBodyFilter(JPH::BodyID(id)));

        for (const JPH::CollideShapeResult& hit : collector.mHits)
        {
            const uint32_t otherId = hit.mBodyID2.GetIndexAndSequenceNumber();
            if (hit.mPenetrationDepth <= minPenetration || !isNonMoving(otherId))
            {
                continue;
            }
            if (record.overlapGroup != 0)
            {
                const auto other = impl.records.find(otherId);
                if (other != impl.records.end() && other->second.overlapGroup == record.overlapGroup)
                {
                    continue;
                }
            }

            const auto pair = std::minmax(id, otherId);
            if (std::find(reported.begin(), reported.end(), std::pair{pair.first, pair.second}) != reported.end())
            {
                continue;
            }
            reported.emplace_back(pair.first, pair.second);

            StaticOverlap overlap;
            overlap.a = BodyHandle{pair.first};
            overlap.b = BodyHandle{pair.second};
            overlap.position = FromJolt(JPH::Vec3(hit.mContactPointOn1));
            overlap.penetration = hit.mPenetrationDepth;
            overlaps.push_back(overlap);
        }
    }

    std::sort(overlaps.begin(), overlaps.end(),
              [](const StaticOverlap& lhs, const StaticOverlap& rhs) { return lhs.penetration > rhs.penetration; });
    return overlaps;
}

uint32_t PhysicsWorld::NewOverlapGroup()
{
    return m_impl->nextOverlapGroup++;
}

void PhysicsWorld::SetOverlapGroup(BodyHandle body, uint32_t group)
{
    const auto it = m_impl->records.find(body.id);
    if (it != m_impl->records.end())
    {
        it->second.overlapGroup = group;
    }
}

void PhysicsWorld::SetTag(BodyHandle body, uint32_t tag)
{
    const auto it = m_impl->records.find(body.id);
    if (it != m_impl->records.end())
    {
        it->second.tag = tag;
    }
}

uint32_t PhysicsWorld::Tag(BodyHandle body) const
{
    const auto it = m_impl->records.find(body.id);
    return it != m_impl->records.end() ? it->second.tag : 0;
}

void PhysicsWorld::DebugDraw(class DebugDraw& draw) const
{
    const Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return;
    }

    for (const auto& [rawId, record] : impl.records)
    {
        const BodyHandle handle{rawId};
        const Transform transform = GetTransform(handle);
        const bool active = IsActive(handle);
        const uint32_t color = record.motion == BodyMotion::Static ? Color::kGreen
                               : active                            ? Color::kYellow
                                                                   : Color::kGrey;

        switch (record.kind)
        {
        case Impl::ShapeKind::Box:
            draw.BoxOriented(transform.Matrix(), record.halfExtents, color);
            break;
        case Impl::ShapeKind::Sphere:
            draw.Sphere(transform.position, record.radius, color);
            break;
        case Impl::ShapeKind::Capsule:
        {
            const glm::vec3 up = glm::vec3(transform.Matrix()[1]) * record.halfHeight;
            draw.Sphere(transform.position + up, record.radius, color, 12);
            draw.Sphere(transform.position - up, record.radius, color, 12);
            draw.Line(transform.position + up, transform.position - up, color);
            break;
        }
        case Impl::ShapeKind::Hull:
        case Impl::ShapeKind::Mesh:
            if (record.meshBounds.IsValid())
            {
                draw.BoxOriented(glm::translate(transform.Matrix(), (record.meshBounds.min + record.meshBounds.max) * 0.5f), record.meshBounds.HalfExtents(), color);
            }
            break;
        }
    }
}

const PhysicsWorld::Stats& PhysicsWorld::GetStats() const
{
    return m_impl->stats;
}

void PhysicsWorld::Stir(const glm::vec3& low, const glm::vec3& high, float drift)
{
    if (!m_impl->initialized)
    {
        return;
    }
    JPH::BodyInterface& bodies = m_impl->system->GetBodyInterface();
    for (const auto& [id, record] : m_impl->records)
    {
        const JPH::BodyID body(id);
        if (record.motion != BodyMotion::Dynamic || !bodies.IsAdded(body) || bodies.GetMotionType(body) != JPH::EMotionType::Dynamic)
        {
            continue;
        }
        const glm::vec3 at = FromJoltR(bodies.GetPosition(body));
        if (glm::any(glm::lessThan(at, low)) || glm::any(glm::greaterThan(at, high)))
        {
            continue;
        }
        bodies.ActivateBody(body);
        if (drift > 0.0f)
        {
            const uint32_t roll = id * 2654435761u;
            const auto way = [&](int shift) { return static_cast<float>((roll >> shift) & 0xFFu) / 127.5f - 1.0f; };
            bodies.AddLinearAndAngularVelocity(body, ToJolt(glm::vec3(way(0), 0.6f + 0.4f * way(8), way(16)) * drift), ToJolt(glm::vec3(way(4), way(12), way(20)) * drift * 2.0f));
        }
    }
}

void PhysicsWorld::SetWeightless(std::vector<std::pair<glm::vec3, glm::vec3>> boxes, std::vector<std::pair<glm::vec3, glm::vec3>> except)
{
    Impl& impl = *m_impl;
    if (!impl.initialized || (boxes == impl.weightless && except == impl.weighted))
    {
        return;
    }
    impl.weightless = std::move(boxes);
    impl.weighted = std::move(except);
    JPH::BodyInterface& bodies = impl.system->GetBodyInterface();
    for (const auto& [id, record] : impl.records)
    {
        const JPH::BodyID body(id);
        if (record.motion == BodyMotion::Dynamic && bodies.IsAdded(body) && bodies.GetMotionType(body) == JPH::EMotionType::Dynamic)
        {
            const float wanted = impl.Weightless(FromJoltR(bodies.GetCenterOfMassPosition(body))) ? 0.0f : 1.0f;
            if (bodies.GetGravityFactor(body) != wanted)
            {
                bodies.SetGravityFactor(body, wanted);
                bodies.ActivateBody(body);
            }
        }
    }
}

void PhysicsWorld::SetGravity(const glm::vec3& gravity)
{
    m_impl->settings.gravity = gravity;
    if (m_impl->initialized)
    {
        m_impl->system->SetGravity(ToJolt(gravity));
    }
}

glm::vec3 PhysicsWorld::GetGravity() const
{
    return m_impl->initialized ? FromJolt(m_impl->system->GetGravity()) : m_impl->settings.gravity;
}

void* PhysicsWorld::NativePhysicsSystem() const
{
    return m_impl->initialized ? m_impl->system.get() : nullptr;
}

void* PhysicsWorld::NativeTempAllocator() const
{
    return m_impl->initialized ? m_impl->tempAllocator.get() : nullptr;
}

} // namespace pred
