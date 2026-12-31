#include "PrefabSystem.hpp"
#include "ComponentJson.hpp"
#include "../ECS/Components.hpp"
#include <filesystem>
#include <fstream>

using json = nlohmann::json;

namespace BGE {

bool PrefabSystem::SaveEntityAsPrefab(Scene& scene, entt::entity entity, const std::string& filepath) {
    json j;
    {
        std::lock_guard lock(scene.Mutex());
        if (!scene.Registry().valid(entity)) return false;
        j = EntityToJson(scene.Registry(), entity);
    }
    // The spawn point decides where an instance goes, so a prefab does not store a position.
    if (j.contains("Transform")) j["Transform"].erase("Position");

    std::error_code ec;
    if (auto dir = std::filesystem::path(filepath).parent_path(); !dir.empty()) std::filesystem::create_directories(dir, ec);
    std::ofstream out(filepath, std::ios::trunc);
    out << j.dump(2, ' ', false, json::error_handler_t::replace);
    out.flush();
    return out.good();
}

entt::entity PrefabSystem::InstantiatePrefab(Scene& scene, const std::string& filepath, const glm::vec3& spawnPos) {
    std::ifstream in(ResolveAssetPath(filepath));
    if (!in.is_open()) return entt::null;
    const json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return entt::null;

    std::lock_guard lock(scene.Mutex());
    const entt::entity e = scene.CreateEntity(EntityNameFromJson(j, "PrefabInstance"));
    ApplyEntityJson(scene.Registry(), e, j);
    scene.Registry().get<TransformComponent>(e).Position = spawnPos;
    return e;
}

} // namespace BGE
