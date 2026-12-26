#include "PrefabSystem.hpp"
#include "../ECS/Components.hpp"
#include <nlohmann/json.hpp>
#include <fstream>

using json = nlohmann::json;

namespace BGE {

bool PrefabSystem::SaveEntityAsPrefab(Scene& scene, entt::entity entity, const std::string& filepath) {
    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto& reg = scene.Registry();
    if (!reg.valid(entity)) return false;

    json j;
    j["name"] = reg.all_of<TagComponent>(entity) ? reg.get<TagComponent>(entity).Tag : "PrefabEntity";
    if (reg.all_of<TransformComponent>(entity)) {
        const auto& tc = reg.get<TransformComponent>(entity);
        j["transform"] = {"rotation", {tc.Rotation.x, tc.Rotation.y, tc.Rotation.z}, "scale", {tc.Scale.x, tc.Scale.y, tc.Scale.z}};
    }
    if (reg.all_of<MeshRendererComponent>(entity)) {
        const auto& mc = reg.get<MeshRendererComponent>(entity);
        j["mesh"] = {"assetPath", mc.AssetPath, "baseColor", {mc.BaseColor.r, mc.BaseColor.g, mc.BaseColor.b, mc.BaseColor.a}, "metallic", mc.Metallic, "roughness", mc.Roughness};
    }
    if (reg.all_of<LightComponent>(entity)) {
        const auto& lc = reg.get<LightComponent>(entity);
        j["light"] = {"type", static_cast<int>(lc.Type), "color", {lc.Color.r, lc.Color.g, lc.Color.b}, "intensity", lc.Intensity, "range", lc.Range};
    }
    if (reg.all_of<ParticleEmitterComponent>(entity)) {
        const auto& pe = reg.get<ParticleEmitterComponent>(entity);
        j["particles"] = {"preset", static_cast<int>(pe.Style), "rate", pe.EmitRate, "lifetime", pe.Lifetime, "speed", pe.Speed, "size", pe.PointSize};
    }
    if (reg.all_of<NavAgentComponent>(entity)) {
        const auto& na = reg.get<NavAgentComponent>(entity);
        j["navAgent"] = {"speed", na.MoveSpeed, "avoidance", na.AvoidanceRadius, "autoPatrol", na.AutoPatrol};
    }
    if (reg.all_of<RigidBodyComponent>(entity)) {
        const auto& rb = reg.get<RigidBodyComponent>(entity);
        j["rigidBody"] = {"type", static_cast<int>(rb.Type), "halfExtents", {rb.BoxHalfExtents.x, rb.BoxHalfExtents.y, rb.BoxHalfExtents.z}};
    }
    if (reg.all_of<ScriptComponent>(entity)) {
        j["luaScript"] = reg.get<ScriptComponent>(entity).ScriptPath;
    }
    if (reg.all_of<CSharpScriptComponent>(entity)) {
        const auto& cs = reg.get<CSharpScriptComponent>(entity);
        j["csharpScript"] = {"assembly", cs.AssemblyPath, "className", cs.ClassName};
    }

    std::ofstream out(filepath);
    if (!out.is_open()) return false;
    out << j.dump(2);
    return true;
}

entt::entity PrefabSystem::InstantiatePrefab(Scene& scene, const std::string& filepath, const glm::vec3& spawnPos) {
    std::ifstream in(filepath);
    if (!in.is_open()) return entt::null;
    json j = json::parse(in, nullptr, false);
    if (j.is_discarded()) return entt::null;

    entt::entity e = scene.CreateEntity(j.value("name", "PrefabInstance"));
    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto& reg = scene.Registry();
    auto& tc = reg.get<TransformComponent>(e);
    tc.Position = spawnPos;
    if (j.contains("transform")) {
        auto& tr = j["transform"];
        if (tr.contains("rotation")) tc.Rotation = {tr["rotation"][0], tr["rotation"][1], tr["rotation"][2]};
        if (tr.contains("scale")) tc.Scale = {tr["scale"][0], tr["scale"][1], tr["scale"][2]};
    }
    if (j.contains("mesh")) {
        auto& mc = reg.emplace<MeshRendererComponent>(e);
        mc.AssetPath = j["mesh"].value("assetPath", "");
        auto& c = j["mesh"]["baseColor"]; mc.BaseColor = {c[0], c[1], c[2], c[3]};
        mc.Metallic = j["mesh"].value("metallic", 0.2f);
        mc.Roughness = j["mesh"].value("roughness", 0.5f);
    }
    if (j.contains("light")) {
        auto& lc = reg.emplace<LightComponent>(e);
        lc.Type = static_cast<LightComponent::LightType>(j["light"].value("type", 0));
        auto& c = j["light"]["color"]; lc.Color = {c[0], c[1], c[2]};
        lc.Intensity = j["light"].value("intensity", 4.0f);
        lc.Range = j["light"].value("range", 14.0f);
    }
    if (j.contains("particles")) {
        auto& pe = reg.emplace<ParticleEmitterComponent>(e);
        pe.Style = static_cast<ParticleEmitterComponent::Preset>(j["particles"].value("preset", 0));
        pe.EmitRate = j["particles"].value("rate", 45.0f);
        pe.Lifetime = j["particles"].value("lifetime", 1.4f);
        pe.Speed = j["particles"].value("speed", 2.4f);
        pe.PointSize = j["particles"].value("size", 18.0f);
    }
    if (j.contains("navAgent")) {
        auto& na = reg.emplace<NavAgentComponent>(e);
        na.MoveSpeed = j["navAgent"].value("speed", 3.0f);
        na.AvoidanceRadius = j["navAgent"].value("avoidance", 1.1f);
        na.AutoPatrol = j["navAgent"].value("autoPatrol", true);
    }
    if (j.contains("rigidBody")) {
        auto& rb = reg.emplace<RigidBodyComponent>(e);
        rb.Type = static_cast<RigidBodyComponent::BodyType>(j["rigidBody"].value("type", 1));
        auto& he = j["rigidBody"]["halfExtents"]; rb.BoxHalfExtents = {he[0], he[1], he[2]};
    }
    if (j.contains("luaScript")) {
        auto& sc = reg.emplace<ScriptComponent>(e);
        sc.ScriptPath = j["luaScript"];
    }
    if (j.contains("csharpScript")) {
        auto& cs = reg.emplace<CSharpScriptComponent>(e);
        cs.AssemblyPath = j["csharpScript"].value("assembly", "");
        cs.ClassName = j["csharpScript"].value("className", "GameScripts.PlayerController");
    }
    return e;
}

} // namespace BGE
