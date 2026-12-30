#include "PhysicsWorld.hpp"
#include "../ECS/Components.hpp"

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

struct PhysicsWorld::Impl {
    std::unique_ptr<TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JobSystemThreadPool> jobSystem;
    BPLayerInterfaceImpl bpInterface;
    ObjectVsBroadPhaseLayerFilterImpl objVsBpFilter;
    ObjectLayerPairFilterImpl objVsObjFilter;
    PhysicsSystem physicsSystem;
};

PhysicsWorld::PhysicsWorld() : m_Impl(std::make_unique<Impl>()) {
    RegisterDefaultAllocator();
    Factory::sInstance = new Factory();
    RegisterTypes();
    m_Impl->tempAllocator = std::make_unique<TempAllocatorImpl>(10 * 1024 * 1024);
    m_Impl->jobSystem = std::make_unique<JobSystemThreadPool>(1024, 1024, 2);
    m_Impl->physicsSystem.Init(1024, 0, 1024, 1024, m_Impl->bpInterface, m_Impl->objVsBpFilter, m_Impl->objVsObjFilter);
}

PhysicsWorld::~PhysicsWorld() {
    UnregisterTypes();
    delete Factory::sInstance;
    Factory::sInstance = nullptr;
}

void PhysicsWorld::OnPlayStart(Scene& scene) {
    std::lock_guard<std::mutex> lock(scene.Mutex());
    BodyInterface& bi = m_Impl->physicsSystem.GetBodyInterface();
    auto view = scene.Registry().view<TransformComponent, RigidBodyComponent>();
    for (auto e : view) {
        auto& tc = view.get<TransformComponent>(e);
        auto& rb = view.get<RigidBodyComponent>(e);
        ShapeSettings::ShapeResult shapeRes;
        bool builtHull = false;
        if (scene.Registry().all_of<MeshRendererComponent>(e)) {
            const auto& mc = scene.Registry().get<MeshRendererComponent>(e);
            if (mc.AssetPath.ends_with(".bdb") && std::filesystem::exists(mc.AssetPath)) {
                auto mesh = brians_engine::ddg::LoadBdbAsPbrMesh(mc.AssetPath);
                if (mesh.Valid && mesh.Positions.size() >= 12) {
                    Array<Vec3> hullPts;
                    hullPts.reserve(mesh.Positions.size() / 3);
                    for (size_t i = 0; i + 2 < mesh.Positions.size(); i += 3) {
                        hullPts.push_back(Vec3(mesh.Positions[i] * tc.Scale.x,
                                               mesh.Positions[i + 1] * tc.Scale.y,
                                               mesh.Positions[i + 2] * tc.Scale.z));
                    }
                    ConvexHullShapeSettings hullSettings(hullPts, 0.02f);
                    shapeRes = hullSettings.Create();
                    builtHull = shapeRes.IsValid();
                }
            }
        }
        if (!builtHull) {
            BoxShapeSettings shapeSettings(Vec3(rb.BoxHalfExtents.x, rb.BoxHalfExtents.y, rb.BoxHalfExtents.z));
            shapeRes = shapeSettings.Create();
        }
        if (!shapeRes.IsValid()) continue;
        EMotionType motion = (rb.Type == RigidBodyComponent::BodyType::Static) ? EMotionType::Static : EMotionType::Dynamic;
        ObjectLayer layer = (rb.Type == RigidBodyComponent::BodyType::Static) ? Layers::NON_MOVING : Layers::MOVING;
        Quat initRot = Quat::sEulerAngles(Vec3(glm::radians(tc.Rotation.x), glm::radians(tc.Rotation.y), glm::radians(tc.Rotation.z)));
        BodyCreationSettings bcs(shapeRes.Get(), RVec3(tc.Position.x, tc.Position.y, tc.Position.z), initRot, motion, layer);
        if (motion == EMotionType::Dynamic) {
            bcs.mRestitution = 0.45f;
            bcs.mFriction = 0.55f;
        }
        Body* body = bi.CreateBody(bcs);
        if (body) {
            bi.AddBody(body->GetID(), EActivation::Activate);
            rb.JoltBodyID = body->GetID().GetIndexAndSequenceNumber();
            rb.Initialized = true;
        }
    }
}

void PhysicsWorld::Step(Scene& scene, float deltaTime) {
    if (deltaTime <= 0.0f) return;
    m_Impl->physicsSystem.Update(deltaTime, 1, m_Impl->tempAllocator.get(), m_Impl->jobSystem.get());
    std::lock_guard<std::mutex> lock(scene.Mutex());
    BodyInterface& bi = m_Impl->physicsSystem.GetBodyInterface();
    auto view = scene.Registry().view<TransformComponent, RigidBodyComponent>();
    for (auto e : view) {
        auto& tc = view.get<TransformComponent>(e);
        auto& rb = view.get<RigidBodyComponent>(e);
        if (!rb.Initialized || rb.Type == RigidBodyComponent::BodyType::Static) continue;
        BodyID id(rb.JoltBodyID);
        RVec3 pos = bi.GetCenterOfMassPosition(id);
        Quat rot = bi.GetRotation(id);
        Vec3 euler = rot.GetEulerAngles();
        tc.Position = {static_cast<float>(pos.GetX()), static_cast<float>(pos.GetY()), static_cast<float>(pos.GetZ())};
        tc.Rotation = {glm::degrees(euler.GetX()), glm::degrees(euler.GetY()), glm::degrees(euler.GetZ())};
    }
}

void PhysicsWorld::OnPlayStop(Scene& scene) {
    std::lock_guard<std::mutex> lock(scene.Mutex());
    BodyInterface& bi = m_Impl->physicsSystem.GetBodyInterface();
    auto view = scene.Registry().view<RigidBodyComponent>();
    for (auto e : view) {
        auto& rb = view.get<RigidBodyComponent>(e);
        if (rb.Initialized) {
            BodyID id(rb.JoltBodyID);
            bi.RemoveBody(id);
            bi.DestroyBody(id);
            rb.Initialized = false;
        }
    }
}

} // namespace BGE
