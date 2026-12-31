#include "PlaySession.hpp"
#include "../Audio/SpatialAudioEngine.hpp"
#include "../Serialization/ComponentJson.hpp"
#include "../Serialization/SceneSerializer.hpp"
#include <chrono>

namespace BGE {

using Clock = std::chrono::steady_clock;
static float MsSince(Clock::time_point t) { return std::chrono::duration<float, std::milli>(Clock::now() - t).count(); }

PlaySession::PlaySession(Scene& scene)
    : m_Scene(scene), m_Api(scene), m_NavMesh(80, 40.0f), m_Scripts(scene, m_Api), m_CSharp(scene, m_Api) {
    m_Api.Physics = &m_Physics;
    m_Api.Particles = &m_Particles;
    m_Scripts.CSharpNotifier = [this](const std::string& c, const std::string& m, int v) { m_CSharp.InvokeStatic(c, m, v); };
}

void PlaySession::Start(TerrainSystem* terrain) {
    std::lock_guard lock(m_Scene.Mutex());
    m_Terrain = terrain;
    m_Api.Reset();
    m_Scripts.Reset();
    m_CSharp.Reset();
    m_Physics.OnPlayStart(m_Scene, terrain);
    m_Audio.OnPlayStart(m_Scene);
    m_NavMesh.BakeObstacles(m_Scene);
    m_Playing = true;
}

void PlaySession::Update(float dt, const glm::vec3& cameraPosition, const glm::vec3& cameraForward) {
    if (!m_Playing || dt <= 0.0f) return;
    dt = std::min(dt, 0.1f); // a stall should not turn into one giant step
    std::lock_guard lock(m_Scene.Mutex());

    auto t = Clock::now();
    m_Api.BeginFrame(dt);
    m_Scripts.Update(dt);
    m_CSharp.Update(dt);
    m_Timings.ScriptMs = MsSince(t);

    m_NavMesh.UpdateAgents(m_Scene, dt);

    t = Clock::now();
    m_Physics.Step(m_Scene, dt);
    m_Timings.PhysicsMs = MsSince(t);

    DispatchContacts();
    FlushDestroyed();
    m_Audio.Update(m_Scene, cameraPosition, cameraForward);
    SpatialAudioEngine::Get().SetListenerTransform(cameraPosition, cameraForward, {0.0f, 1.0f, 0.0f});
    LoadPendingScene();
}

void PlaySession::DispatchContacts() {
    for (const auto& c : m_Physics.TakeContacts()) {
        // Either side may destroy the other, so check again before each call.
        for (const auto& [self, other] : {std::pair{c.A, c.B}, std::pair{c.B, c.A}}) {
            if (!m_Api.IsAlive(self) || !m_Api.IsAlive(other)) continue;
            m_Scripts.OnTriggerEnter(self, other);
            if (m_Api.IsAlive(self) && m_Api.IsAlive(other)) m_CSharp.OnTriggerEnter(self, other);
        }
    }
}

void PlaySession::FlushDestroyed() {
    for (int pass = 0; pass < 8; ++pass) { // OnDestroy may destroy more entities
        const auto dead = m_Api.TakeDestroyed();
        if (dead.empty()) return;
        for (auto e : dead) {
            m_Scripts.OnEntityDestroyed(e);
            m_CSharp.OnEntityDestroyed(e);
            m_Scene.DestroyEntity(e);
        }
    }
}

void PlaySession::LoadPendingScene() {
    const auto path = m_Api.TakePendingScene();
    if (!path) return;
    m_Physics.OnPlayStop(m_Scene);
    m_Audio.OnPlayStop(m_Scene);
    SceneSerializer serializer(m_Scene, m_Terrain);
    if (!serializer.DeserializeFromJSON(ResolveAssetPath(*path))) m_Api.Log("[Scene] " + serializer.GetError());
    m_Particles.Clear();
    Start(m_Terrain);
}

void PlaySession::Stop() {
    if (!m_Playing) return;
    std::lock_guard lock(m_Scene.Mutex());
    m_Playing = false;
    m_Physics.OnPlayStop(m_Scene);
    m_Audio.OnPlayStop(m_Scene);
    m_Scripts.Reset();
    m_CSharp.Reset();
    m_Api.Reset();
}

} // namespace BGE
