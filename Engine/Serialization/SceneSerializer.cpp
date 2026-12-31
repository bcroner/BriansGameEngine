#include "SceneSerializer.hpp"
#include "../ECS/Components.hpp"
#include "GLBAssetLoader.hpp"
#include <nlohmann/json.hpp>
#include <fstream>

using json = nlohmann::json;

namespace BGE {

bool SceneSerializer::SerializeToJSON(const std::string& filepath) {
    std::lock_guard<std::mutex> lock(m_Scene.Mutex());
    json root;
    root["Scene"] = m_Scene.GetName();
    root["Entities"] = json::array();

    auto& reg = m_Scene.Registry();
    for (auto entity : reg.view<TagComponent>()) {
        if (reg.all_of<EditorOnlyComponent>(entity)) continue;
        json entJson;
        if (reg.all_of<TagComponent>(entity)) {
            entJson["Tag"] = reg.get<TagComponent>(entity).Tag;
        }
        if (reg.all_of<TransformComponent>(entity)) {
            const auto& tc = reg.get<TransformComponent>(entity);
            entJson["Transform"] = {
                {"Position", {tc.Position.x, tc.Position.y, tc.Position.z}},
                {"Rotation", {tc.Rotation.x, tc.Rotation.y, tc.Rotation.z}},
                {"Scale",    {tc.Scale.x, tc.Scale.y, tc.Scale.z}}
            };
        }
        if (reg.all_of<MeshRendererComponent>(entity)) {
            const auto& mc = reg.get<MeshRendererComponent>(entity);
            entJson["MeshRenderer"] = {
                {"AssetPath", mc.AssetPath},
                {"BaseColor", {mc.BaseColor.r, mc.BaseColor.g, mc.BaseColor.b, mc.BaseColor.a}}
            };
        }
        if (reg.all_of<ScriptComponent>(entity)) {
            const auto& sc = reg.get<ScriptComponent>(entity);
            entJson["Script"] = {{"ScriptPath", sc.ScriptPath}, {"Active", sc.Active}};
        }
        if (reg.all_of<CinemaCharacterComponent>(entity)) {
            const auto& cc = reg.get<CinemaCharacterComponent>(entity);
            entJson["CinemaCharacter"] = {
                {"Role", cc.Role},
                {"SyncWithLiveServer", cc.SyncWithLiveServer},
                {"AllowLethalResolution", cc.AllowLethalResolution},
                {"Openness", cc.Openness},
                {"Conscientiousness", cc.Conscientiousness},
                {"Extraversion", cc.Extraversion},
                {"Agreeableness", cc.Agreeableness},
                {"Neuroticism", cc.Neuroticism}
            };
        }
        root["Entities"].push_back(entJson);
    }

    std::ofstream out(filepath);
    if (!out.is_open()) return false;
    out << root.dump(4);
    return true;
}

bool SceneSerializer::DeserializeFromJSON(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in.is_open()) return false;

    json root;
    in >> root;
    m_Scene.SetName(root.value("Scene", "LoadedScene"));

    for (const auto& entJson : root["Entities"]) {
        std::string tag = entJson.value("Tag", "Entity");
        entt::entity entity = m_Scene.CreateEntity(tag);

        if (entJson.contains("Transform")) {
            auto& tc = m_Scene.Registry().get<TransformComponent>(entity);
            auto p = entJson["Transform"]["Position"];
            auto r = entJson["Transform"]["Rotation"];
            auto s = entJson["Transform"]["Scale"];
            tc.Position = {p[0], p[1], p[2]};
            tc.Rotation = {r[0], r[1], r[2]};
            tc.Scale    = {s[0], s[1], s[2]};
        }
        if (entJson.contains("MeshRenderer")) {
            auto& mc = m_Scene.Registry().emplace<MeshRendererComponent>(entity);
            mc.AssetPath = entJson["MeshRenderer"].value("AssetPath", "");
            auto c = entJson["MeshRenderer"]["BaseColor"];
            mc.BaseColor = {c[0], c[1], c[2], c[3]};
            if (!mc.AssetPath.empty()) {
                auto mesh = GLBAssetLoader::LoadGLTFOrGLB(mc.AssetPath);
                mc.Loaded = mesh.Valid;
                mc.VertexCount = static_cast<uint32_t>(mesh.Positions.size() / 3);
                mc.IndexCount = static_cast<uint32_t>(mesh.Indices.size());
            }
        }
        if (entJson.contains("Script")) {
            auto& sc = m_Scene.Registry().emplace<ScriptComponent>(entity);
            sc.ScriptPath = entJson["Script"].value("ScriptPath", "");
            sc.Active = entJson["Script"].value("Active", true);
        }
        if (entJson.contains("CinemaCharacter")) {
            const auto& cj = entJson["CinemaCharacter"];
            auto& cc = m_Scene.Registry().emplace<CinemaCharacterComponent>(entity);
            cc.Role = cj.value("Role", std::string("protagonist"));
            cc.SyncWithLiveServer = cj.value("SyncWithLiveServer", true);
            cc.AllowLethalResolution = cj.value("AllowLethalResolution", true);
            cc.Openness = cj.value("Openness", 0.65f);
            cc.Conscientiousness = cj.value("Conscientiousness", 0.12f);
            cc.Extraversion = cj.value("Extraversion", 0.70f);
            cc.Agreeableness = cj.value("Agreeableness", 0.35f);
            cc.Neuroticism = cj.value("Neuroticism", 0.30f);
        }
    }
    return true;
}

} // namespace BGE
