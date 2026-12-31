#include "Scene.hpp"
#include "Components.hpp"

namespace BGE {

entt::entity Scene::CreateEntity(const std::string& name) {
    std::lock_guard lock(m_SceneMutex);
    entt::entity entity = m_Registry.create();
    m_Registry.emplace<TagComponent>(entity, name);
    m_Registry.emplace<TransformComponent>(entity);
    return entity;
}

void Scene::DestroyEntity(entt::entity entity) {
    std::lock_guard lock(m_SceneMutex);
    if (m_Registry.valid(entity)) {
        m_Registry.destroy(entity);
    }
}

entt::entity Scene::FindEntityByName(const std::string& name) {
    std::lock_guard lock(m_SceneMutex);
    auto view = m_Registry.view<TagComponent>();
    for (auto entity : view) {
        if (view.get<TagComponent>(entity).Tag == name) {
            return entity;
        }
    }
    return entt::null;
}

void Scene::Clear() {
    std::lock_guard lock(m_SceneMutex);
    m_Registry.clear();
    m_Environment = {};
}

} // namespace BGE
