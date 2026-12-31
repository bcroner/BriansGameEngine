#include "SceneSerializer.hpp"
#include "ComponentJson.hpp"
#include "../ECS/Components.hpp"
#include <algorithm>
#include <fstream>
#include <unordered_set>

using json = nlohmann::json;

namespace BGE {

json SceneSerializer::ToJson() {
    std::lock_guard lock(m_Scene.Mutex());
    json root;
    root["Scene"] = m_Scene.GetName();
    root["Version"] = 2;
    root["Environment"] = EnvironmentToJson(m_Scene.Environment());
    root["Entities"] = json::array();

    auto& reg = m_Scene.Registry();
    std::vector<entt::entity> order;
    for (auto e : reg.view<TagComponent>()) order.push_back(e);
    std::reverse(order.begin(), order.end()); // views run newest first; save in creation order
    for (auto e : order) root["Entities"].push_back(EntityToJson(reg, e));

    if (m_Terrain && m_Terrain->HasContent()) root["Terrain"] = m_Terrain->ToJson();
    return root;
}

bool SceneSerializer::SerializeToJSON(const std::string& filepath) {
    const std::string text = ToJson().dump(4, ' ', false, json::error_handler_t::replace);
    std::ofstream out(filepath, std::ios::trunc);
    out << text;
    out.flush();
    if (out.good()) return true;
    m_Error = "Could not write " + filepath;
    return false;
}

void SceneSerializer::FromJson(const json& root) {
    std::lock_guard lock(m_Scene.Mutex());
    m_Scene.Clear();
    std::string name = "LoadedScene";
    for (const char* k : {"Scene", "sceneName", "scene"})
        if (root.contains(k) && root[k].is_string()) { name = root[k].get<std::string>(); break; }
    m_Scene.SetName(name);

    for (const char* k : {"Environment", "environment"})
        if (root.contains(k)) ApplyEnvironmentJson(m_Scene.Environment(), root[k]);

    for (const char* k : {"Entities", "entities"}) {
        if (!root.contains(k) || !root[k].is_array()) continue;
        for (const auto& ej : root[k]) {
            if (!ej.is_object()) continue;
            const auto e = m_Scene.CreateEntity(EntityNameFromJson(ej, "Entity"));
            ApplyEntityJson(m_Scene.Registry(), e, ej);
        }
        break;
    }

    if (m_Terrain) {
        m_Terrain->Reset();
        if (root.contains("Terrain")) m_Terrain->FromJson(root["Terrain"]);
    }
}

bool SceneSerializer::DeserializeFromJSON(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in.is_open()) { m_Error = "Could not open " + filepath; return false; }
    const json root = json::parse(in, nullptr, false);
    if (root.is_discarded()) { m_Error = filepath + " is not valid JSON"; return false; }
    if (!root.is_object() || !(root.contains("Entities") || root.contains("entities"))) {
        m_Error = filepath + " is not a scene file (no entity list)";
        return false;
    }
    FromJson(root);
    m_Error.clear();
    return true;
}

void SceneSnapshot::Capture(Scene& scene) {
    std::lock_guard lock(scene.Mutex());
    m_Entities.clear();
    for (auto e : scene.Registry().view<TagComponent>()) m_Entities.emplace_back(e, EntityToJson(scene.Registry(), e));
    m_Environment = scene.Environment();
    m_Name = scene.GetName();
    m_Valid = true;
}

void SceneSnapshot::Restore(Scene& scene) {
    if (!m_Valid) return;
    std::lock_guard lock(scene.Mutex());
    auto& reg = scene.Registry();

    std::unordered_set<entt::entity> keep;
    for (const auto& [e, j] : m_Entities) keep.insert(e);
    std::vector<entt::entity> spawned;
    for (auto e : reg.view<TagComponent>()) if (!keep.contains(e)) spawned.push_back(e);
    for (auto e : spawned) reg.destroy(e);

    for (const auto& [saved, j] : m_Entities) {
        entt::entity e = saved;
        MeshRendererComponent mesh;
        const bool hadMesh = reg.valid(e) && reg.all_of<MeshRendererComponent>(e);
        if (hadMesh) mesh = reg.get<MeshRendererComponent>(e);
        if (!reg.valid(e)) e = reg.create(saved);
        RemoveSerializableComponents(reg, e);
        reg.emplace_or_replace<TagComponent>(e);
        reg.emplace_or_replace<TransformComponent>(e);
        ApplyEntityJson(reg, e, j);
        // Keep mesh bookkeeping when the asset did not change, so nothing is reloaded needlessly.
        if (auto* mc = reg.try_get<MeshRendererComponent>(e); mc && hadMesh && mesh.AssetPath == mc->AssetPath) {
            mc->VertexCount = mesh.VertexCount; mc->IndexCount = mesh.IndexCount; mc->Loaded = mesh.Loaded;
            mc->HasAlbedoTex = mesh.HasAlbedoTex; mc->HasNormalTex = mesh.HasNormalTex; mc->HasSkin = mesh.HasSkin;
            mc->PendingUpload = mesh.PendingUpload;
        }
    }
    scene.Environment() = m_Environment;
    scene.SetName(m_Name);
    m_Valid = false;
}

} // namespace BGE
