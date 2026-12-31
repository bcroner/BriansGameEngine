#include "PhysicsWorld.hpp"
#include "../ECS/Components.hpp"
#include "../World/TerrainSystem.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include "generative_bridge/BdbPbrBridge.hpp"
#include <filesystem>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>
#include <unordered_map>

using namespace JPH;

namespace {
namespace Layers {
    static constexpr ObjectLayer NON_MOVING = 0;
    static constexpr ObjectLayer MOVING = 1;
    static constexpr ObjectLayer NUM_LAYERS = 2;
};

class ObjectLayerPairFilterImpl : public ObjectLayerPairFilter {
public:
    bool ShouldCollide(ObjectLayer inObject1, ObjectLayer inObject2) const override {
        if (inObject1 == Layers::NON_MOVING) return inObject2 == Layers::MOVING;
        return true;
    }
};

namespace BroadPhaseLayers {
    static constexpr BroadPhaseLayer NON_MOVING(0);
    static constexpr BroadPhaseLayer MOVING(1);
    static constexpr uint NUM_LAYERS(2);
};

class BPLayerInterfaceImpl final : public BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        mObjectToBroadPhase[Layers::NON_MOVING] = BroadPhaseLayers::NON_MOVING;
        mObjectToBroadPhase[Layers::MOVING] = BroadPhaseLayers::MOVING;
    }
    uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::NUM_LAYERS; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer inLayer) const override { return mObjectToBroadPhase[inLayer]; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer inLayer) const override {
        return inLayer == BroadPhaseLayers::NON_MOVING ? "NON_MOVING" : "MOVING";
    }
#endif
private:
    BroadPhaseLayer mObjectToBroadPhase[Layers::NUM_LAYERS];
};

class ObjectVsBroadPhaseLayerFilterImpl : public ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(ObjectLayer inLayer1, BroadPhaseLayer inLayer2) const override {
        if (inLayer1 == Layers::NON_MOVING) return inLayer2 == BroadPhaseLayers::MOVING;
        return true;
    }
};
} // namespace

namespace BGE {

namespace {

// Jolt's factory and type registry are process-wide, so share them between worlds.
struct JoltRuntime {
    JoltRuntime() {
        RegisterDefaultAllocator();
        Factory::sInstance = new Factory();
        RegisterTypes();
    }
    ~JoltRuntime() {
        UnregisterTypes();
        delete Factory::sInstance;
        Factory::sInstance = nullptr;
    }
};

std::shared_ptr<JoltRuntime> AcquireJolt() {
    static std::mutex mutex;
    static std::weak_ptr<JoltRuntime> shared;
    std::lock_guard lock(mutex);
    auto rt = shared.lock();
    if (!rt) { rt = std::make_shared<JoltRuntime>(); shared = rt; }
    return rt;
}

class ContactCollector final : public ContactListener {
public:
    void OnContactAdded(const Body& a, const Body& b, const ContactManifold&, ContactSettings&) override {
        std::lock_guard lock(m_Mutex); // called from Jolt's worker threads
        m_Pairs.emplace_back(a.GetID(), b.GetID());
    }
    std::vector<std::pair<BodyID, BodyID>> Take() {
        std::lock_guard lock(m_Mutex);
        return std::exchange(m_Pairs, {});
    }
private:
    std::mutex m_Mutex;
    std::vector<std::pair<BodyID, BodyID>> m_Pairs;
};

RVec3 ToJoltR(const glm::vec3& v) { return RVec3(v.x, v.y, v.z); }
Vec3 ToJolt(const glm::vec3& v) { return Vec3(v.x, v.y, v.z); }
Quat ToJoltRotation(const glm::vec3& eulerDeg) { return Quat::sEulerAngles(ToJolt(glm::radians(eulerDeg))).Normalized(); }

ShapeRefC MakeShape(const entt::registry& reg, entt::entity e, const TransformComponent& tc, const RigidBodyComponent& rb) {
    if (const auto* mc = reg.try_get<MeshRendererComponent>(e); mc && mc->AssetPath.ends_with(".bdb") && std::filesystem::exists(mc->AssetPath)) {
        const auto mesh = brians_engine::ddg::LoadBdbAsPbrMesh(mc->AssetPath);
        if (mesh.Valid && mesh.Positions.size() >= 12) {
            Array<Vec3> pts;
            pts.reserve(mesh.Positions.size() / 3);
            for (size_t i = 0; i + 2 < mesh.Positions.size(); i += 3)
                pts.push_back(Vec3(mesh.Positions[i] * tc.Scale.x, mesh.Positions[i + 1] * tc.Scale.y, mesh.Positions[i + 2] * tc.Scale.z));
            if (auto res = ConvexHullShapeSettings(pts, 0.02f).Create(); res.IsValid()) return res.Get();
        }
    }
    const Vec3 half(std::max(0.01f, std::abs(rb.BoxHalfExtents.x)), std::max(0.01f, std::abs(rb.BoxHalfExtents.y)), std::max(0.01f, std::abs(rb.BoxHalfExtents.z)));
    const float radius = std::min(cDefaultConvexRadius, half.ReduceMin() * 0.5f);
    auto res = BoxShapeSettings(half, radius).Create();
    return res.IsValid() ? res.Get() : ShapeRefC();
}

} // namespace

struct PhysicsWorld::Impl {
    std::shared_ptr<JoltRuntime> runtime = AcquireJolt(); // first member: outlives everything below
    std::unique_ptr<TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JobSystemThreadPool> jobSystem;
    BPLayerInterfaceImpl bpInterface;
    ObjectVsBroadPhaseLayerFilterImpl objVsBpFilter;
    ObjectLayerPairFilterImpl objVsObjFilter;
    ContactCollector contacts;
    PhysicsSystem physicsSystem;
    std::unordered_map<uint32_t, entt::entity> bodies; // body id -> entity
    BodyID terrain;
    bool playing = false;

    void Remove(uint32_t id) {
        BodyInterface& bi = physicsSystem.GetBodyInterface();
        bi.RemoveBody(BodyID(id));
        bi.DestroyBody(BodyID(id));
    }
};

PhysicsWorld::PhysicsWorld() : m_Impl(std::make_unique<Impl>()) {
    const int workers = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 8);
    m_Impl->tempAllocator = std::make_unique<TempAllocatorImpl>(32 * 1024 * 1024);
    m_Impl->jobSystem = std::make_unique<JobSystemThreadPool>(cMaxPhysicsJobs, cMaxPhysicsBarriers, workers);
    m_Impl->physicsSystem.Init(8192, 0, 8192, 8192, m_Impl->bpInterface, m_Impl->objVsBpFilter, m_Impl->objVsObjFilter);
    m_Impl->physicsSystem.SetContactListener(&m_Impl->contacts);
}

PhysicsWorld::~PhysicsWorld() {
    for (const auto& [id, e] : m_Impl->bodies) m_Impl->Remove(id);
    if (!m_Impl->terrain.IsInvalid()) m_Impl->Remove(m_Impl->terrain.GetIndexAndSequenceNumber());
}

void PhysicsWorld::OnPlayStart(Scene& scene, const TerrainSystem* terrain) {
    std::lock_guard lock(scene.Mutex());
    OnPlayStop(scene);
    m_Impl->playing = true;

    if (terrain && terrain->HasRelief()) {
        VertexList verts;
        const auto& v = terrain->GetVertices(); // pos(3) + normal(3) + uv(2)
        for (size_t i = 0; i + 7 < v.size(); i += 8) verts.push_back(Float3(v[i], v[i + 1], v[i + 2]));
        IndexedTriangleList tris;
        const auto& idx = terrain->GetIndices();
        for (size_t i = 0; i + 2 < idx.size(); i += 3) tris.push_back(IndexedTriangle(idx[i], idx[i + 1], idx[i + 2]));
        if (auto res = MeshShapeSettings(verts, tris).Create(); res.IsValid()) {
            BodyCreationSettings bcs(res.Get(), RVec3::sZero(), Quat::sIdentity(), EMotionType::Static, Layers::NON_MOVING);
            m_Impl->terrain = m_Impl->physicsSystem.GetBodyInterface().CreateAndAddBody(bcs, EActivation::DontActivate);
        }
    }
    SyncBodies(scene);
    m_Impl->physicsSystem.OptimizeBroadPhase();
}

// Makes the Jolt world match the scene: drops bodies whose entity is gone, creates bodies for new
// components and moves bodies whose transform was changed by a script, the nav mesh or the editor.
void PhysicsWorld::SyncBodies(Scene& scene) {
    BodyInterface& bi = m_Impl->physicsSystem.GetBodyInterface();
    auto& reg = scene.Registry();

    std::erase_if(m_Impl->bodies, [&](const auto& kv) {
        const auto* rb = reg.valid(kv.second) ? reg.try_get<RigidBodyComponent>(kv.second) : nullptr;
        if (rb && rb->Initialized && rb->JoltBodyID == kv.first) return false;
        m_Impl->Remove(kv.first);
        return true;
    });

    auto view = reg.view<TransformComponent, RigidBodyComponent>();
    for (auto e : view) {
        auto& tc = view.get<TransformComponent>(e);
        auto& rb = view.get<RigidBodyComponent>(e);

        if (rb.Initialized) {
            if (tc.Position != rb.SyncedPosition || tc.Rotation != rb.SyncedRotation) {
                bi.SetPositionAndRotation(BodyID(rb.JoltBodyID), ToJoltR(tc.Position), ToJoltRotation(tc.Rotation), EActivation::Activate);
                rb.SyncedPosition = tc.Position;
                rb.SyncedRotation = tc.Rotation;
            }
            continue;
        }

        const ShapeRefC shape = MakeShape(reg, e, tc, rb);
        if (!shape) continue;
        const bool isStatic = rb.Type == RigidBodyComponent::BodyType::Static;
        const EMotionType motion = isStatic ? EMotionType::Static
                                 : rb.Type == RigidBodyComponent::BodyType::Kinematic ? EMotionType::Kinematic : EMotionType::Dynamic;
        BodyCreationSettings bcs(shape, ToJoltR(tc.Position), ToJoltRotation(tc.Rotation), motion, isStatic ? Layers::NON_MOVING : Layers::MOVING);
        bcs.mFriction = rb.Friction;
        bcs.mRestitution = rb.Restitution;
        bcs.mGravityFactor = rb.GravityFactor;
        bcs.mIsSensor = rb.IsSensor;
        bcs.mCollideKinematicVsNonDynamic = rb.IsSensor; // so moving triggers notice walls and each other
        if (motion == EMotionType::Dynamic) {
            bcs.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
            bcs.mMassPropertiesOverride.mMass = std::max(0.001f, rb.Mass);
        }
        if (rb.LockRotation && !isStatic)
            bcs.mAllowedDOFs = EAllowedDOFs::TranslationX | EAllowedDOFs::TranslationY | EAllowedDOFs::TranslationZ;

        const BodyID id = bi.CreateAndAddBody(bcs, EActivation::Activate);
        if (id.IsInvalid()) continue; // body limit reached
        rb.JoltBodyID = id.GetIndexAndSequenceNumber();
        rb.Initialized = true;
        rb.SyncedPosition = tc.Position;
        rb.SyncedRotation = tc.Rotation;
        m_Impl->bodies[rb.JoltBodyID] = e;
    }
}

void PhysicsWorld::Step(Scene& scene, float deltaTime) {
    if (deltaTime <= 0.0f || !m_Impl->playing) return;
    std::lock_guard lock(scene.Mutex());
    SyncBodies(scene);

    // Keep each collision step at 1/60 s or less; drop time instead of spiralling after a long stall.
    const float dt = std::min(deltaTime, 0.1f);
    const int steps = std::max(1, static_cast<int>(std::ceil(dt * 60.0f - 0.01f)));
    m_Impl->physicsSystem.Update(dt, steps, m_Impl->tempAllocator.get(), m_Impl->jobSystem.get());

    BodyInterface& bi = m_Impl->physicsSystem.GetBodyInterface();
    auto view = scene.Registry().view<TransformComponent, RigidBodyComponent>();
    for (auto e : view) {
        auto& tc = view.get<TransformComponent>(e);
        auto& rb = view.get<RigidBodyComponent>(e);
        if (!rb.Initialized || rb.Type == RigidBodyComponent::BodyType::Static) continue;
        RVec3 pos;
        Quat rot;
        bi.GetPositionAndRotation(BodyID(rb.JoltBodyID), pos, rot);
        const glm::vec3 p(static_cast<float>(pos.GetX()), static_cast<float>(pos.GetY()), static_cast<float>(pos.GetZ()));
        if (p != tc.Position) tc.Position = p;
        // Euler angles are not unique, so leave the component alone unless the body really turned.
        if (!rb.LockRotation && !rot.IsClose(ToJoltRotation(tc.Rotation), 1.0e-10f) && !(-rot).IsClose(ToJoltRotation(tc.Rotation), 1.0e-10f)) {
            const Vec3 euler = rot.GetEulerAngles();
            tc.Rotation = {glm::degrees(euler.GetX()), glm::degrees(euler.GetY()), glm::degrees(euler.GetZ())};
        }
        rb.SyncedPosition = tc.Position;
        rb.SyncedRotation = tc.Rotation;
    }
}

void PhysicsWorld::OnPlayStop(Scene& scene) {
    std::lock_guard lock(scene.Mutex());
    for (const auto& [id, e] : m_Impl->bodies) m_Impl->Remove(id);
    m_Impl->bodies.clear();
    if (!m_Impl->terrain.IsInvalid()) m_Impl->Remove(m_Impl->terrain.GetIndexAndSequenceNumber());
    m_Impl->terrain = BodyID();
    m_Impl->contacts.Take();
    m_Impl->playing = false;
    for (auto e : scene.Registry().view<RigidBodyComponent>()) {
        auto& rb = scene.Registry().get<RigidBodyComponent>(e);
        rb.Initialized = false;
        rb.JoltBodyID = 0xFFFFFFFF;
    }
}

bool PhysicsWorld::SetLinearVelocity(Scene& scene, entt::entity e, const glm::vec3& velocity) {
    std::lock_guard lock(scene.Mutex());
    if (!m_Impl->playing || !scene.Registry().valid(e) || !scene.Registry().all_of<RigidBodyComponent>(e)) return false;
    if (!scene.Registry().get<RigidBodyComponent>(e).Initialized) SyncBodies(scene);
    const auto& rb = scene.Registry().get<RigidBodyComponent>(e);
    if (!rb.Initialized || rb.Type == RigidBodyComponent::BodyType::Static) return false;
    m_Impl->physicsSystem.GetBodyInterface().SetLinearVelocity(BodyID(rb.JoltBodyID), ToJolt(velocity));
    return true;
}

bool PhysicsWorld::ApplyImpulse(Scene& scene, entt::entity e, const glm::vec3& impulse) {
    std::lock_guard lock(scene.Mutex());
    if (!m_Impl->playing || !scene.Registry().valid(e) || !scene.Registry().all_of<RigidBodyComponent>(e)) return false;
    if (!scene.Registry().get<RigidBodyComponent>(e).Initialized) SyncBodies(scene);
    const auto& rb = scene.Registry().get<RigidBodyComponent>(e);
    if (!rb.Initialized || rb.Type != RigidBodyComponent::BodyType::Dynamic) return false;
    m_Impl->physicsSystem.GetBodyInterface().AddImpulse(BodyID(rb.JoltBodyID), ToJolt(impulse));
    return true;
}

glm::vec3 PhysicsWorld::GetLinearVelocity(Scene& scene, entt::entity e) const {
    std::lock_guard lock(scene.Mutex());
    const auto* rb = scene.Registry().valid(e) ? scene.Registry().try_get<RigidBodyComponent>(e) : nullptr;
    if (!m_Impl->playing || !rb || !rb->Initialized) return glm::vec3(0.0f);
    const Vec3 v = m_Impl->physicsSystem.GetBodyInterface().GetLinearVelocity(BodyID(rb->JoltBodyID));
    return {v.GetX(), v.GetY(), v.GetZ()};
}

std::vector<ContactEvent> PhysicsWorld::TakeContacts() {
    std::vector<ContactEvent> out;
    for (const auto& [a, b] : m_Impl->contacts.Take()) {
        const auto ia = m_Impl->bodies.find(a.GetIndexAndSequenceNumber());
        const auto ib = m_Impl->bodies.find(b.GetIndexAndSequenceNumber());
        if (ia != m_Impl->bodies.end() && ib != m_Impl->bodies.end()) out.push_back({ia->second, ib->second});
    }
    return out;
}

size_t PhysicsWorld::GetBodyCount() const { return m_Impl->bodies.size(); }

} // namespace BGE
