#pragma once
#include <entt/entt.hpp>
#include <string>
#include <mutex>

namespace BGE {

class Scene {
public:
    Scene(const std::string& name = "UntitledScene") : m_Name(name) {}

    entt::entity CreateEntity(const std::string& name = "GameObject");
    void DestroyEntity(entt::entity entity);
    entt::entity FindEntityByName(const std::string& name);

    entt::registry& Registry() { return m_Registry; }
    std::mutex& Mutex() { return m_SceneMutex; }
    const std::string& GetName() const { return m_Name; }
    void SetName(const std::string& name) { m_Name = name; }

private:
    std::string m_Name;
    entt::registry m_Registry;
    std::mutex m_SceneMutex;
};

} // namespace BGE
