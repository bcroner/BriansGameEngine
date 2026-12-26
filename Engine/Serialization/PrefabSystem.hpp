#pragma once
#include "../ECS/Scene.hpp"
#include <glm/glm.hpp>
#include <string>

namespace BGE {

class PrefabSystem {
public:
    static bool SaveEntityAsPrefab(Scene& scene, entt::entity entity, const std::string& filepath);
    static entt::entity InstantiatePrefab(Scene& scene, const std::string& filepath, const glm::vec3& spawnPos = {0.0f, 1.0f, 0.0f});
};

} // namespace BGE
