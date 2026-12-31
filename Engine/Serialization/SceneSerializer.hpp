#pragma once
#include "../ECS/Scene.hpp"
#include "../World/TerrainSystem.hpp"
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

namespace BGE {

class SceneSerializer {
public:
    // Pass the terrain to include sculpted heights and foliage in the file.
    explicit SceneSerializer(Scene& scene, TerrainSystem* terrain = nullptr) : m_Scene(scene), m_Terrain(terrain) {}

    bool SerializeToJSON(const std::string& filepath);

    // Replaces the current scene. On a missing or malformed file it returns false and leaves the
    // scene untouched; GetError() says why.
    bool DeserializeFromJSON(const std::string& filepath);
    const std::string& GetError() const { return m_Error; }

    nlohmann::json ToJson();
    void FromJson(const nlohmann::json& root);

private:
    Scene& m_Scene;
    TerrainSystem* m_Terrain;
    std::string m_Error;
};

// Remembers a scene when Play starts and puts it back on Stop. Entities keep their ids, so the
// editor selection and uploaded meshes stay valid.
class SceneSnapshot {
public:
    void Capture(Scene& scene);
    void Restore(Scene& scene);
    bool IsValid() const { return m_Valid; }

private:
    std::vector<std::pair<entt::entity, nlohmann::json>> m_Entities;
    SceneEnvironment m_Environment;
    std::string m_Name;
    bool m_Valid = false;
};

} // namespace BGE
