#pragma once
// The game loop shared by the editor's Play button and the standalone player.
#include "../AI/NavMeshSystem.hpp"
#include "../Audio/AudioEngine.hpp"
#include "../FX/ParticleSystem.hpp"
#include "../Physics/PhysicsWorld.hpp"
#include "../Scripting/CSharpHost.hpp"
#include "../Scripting/ScriptEngine.hpp"
#include "../World/TerrainSystem.hpp"
#include "GameplayApi.hpp"

namespace BGE {

struct PlayTimings { float ScriptMs = 0.0f, PhysicsMs = 0.0f; };

class PlaySession {
public:
    explicit PlaySession(Scene& scene);

    void Start(TerrainSystem* terrain = nullptr);
    void Update(float dt, const glm::vec3& cameraPosition, const glm::vec3& cameraForward);
    void Stop();
    bool IsPlaying() const { return m_Playing; }

    GameplayApi& Api() { return m_Api; }
    ScriptEngine& Scripts() { return m_Scripts; }
    CSharpHost& CSharp() { return m_CSharp; }
    PhysicsWorld& Physics() { return m_Physics; }
    NavMeshSystem& NavMesh() { return m_NavMesh; }
    ParticleSystem& Particles() { return m_Particles; }
    const PlayTimings& Timings() const { return m_Timings; }

private:
    void DispatchContacts();
    void FlushDestroyed();
    void LoadPendingScene();

    Scene& m_Scene;
    TerrainSystem* m_Terrain = nullptr;
    GameplayApi m_Api;
    ParticleSystem m_Particles;
    PhysicsWorld m_Physics;
    AudioEngine m_Audio;
    NavMeshSystem m_NavMesh;
    ScriptEngine m_Scripts;
    CSharpHost m_CSharp;
    PlayTimings m_Timings;
    bool m_Playing = false;
};

} // namespace BGE
