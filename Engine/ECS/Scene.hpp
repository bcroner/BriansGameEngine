#pragma once
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <mutex>
#include <string>

namespace BGE {

// Scene-wide lighting. LightDirection points the way the light travels (from the sun to the ground).
struct SceneEnvironment {
    glm::vec3 AmbientLight{0.22f, 0.22f, 0.22f};
    glm::vec3 LightDirection{-0.6f, -1.0f, -0.4f};
    glm::vec3 LightColor{1.0f, 1.0f, 1.0f};
    float LightIntensity = 1.0f;
    bool CastShadows = true;
};

class Scene {
public:
    // Recursive so that code already holding the lock (editor UI, script callbacks) can call
    // helpers that take it themselves.
    using MutexType = std::recursive_mutex;

    Scene(const std::string& name = "UntitledScene") : m_Name(name) {}

    entt::entity CreateEntity(const std::string& name = "GameObject");
    void DestroyEntity(entt::entity entity);
    entt::entity FindEntityByName(const std::string& name);
    void Clear();

    entt::registry& Registry() { return m_Registry; }
    const entt::registry& Registry() const { return m_Registry; }
    MutexType& Mutex() { return m_SceneMutex; }
    SceneEnvironment& Environment() { return m_Environment; }
    const SceneEnvironment& Environment() const { return m_Environment; }
    const std::string& GetName() const { return m_Name; }
    void SetName(const std::string& name) { m_Name = name; }

private:
    std::string m_Name;
    entt::registry m_Registry;
    SceneEnvironment m_Environment;
    MutexType m_SceneMutex;
};

} // namespace BGE
