#include "ComponentJson.hpp"
#include "../ECS/Components.hpp"
#include <filesystem>
#include <initializer_list>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace BGE {

namespace {

const json* Find(const json& j, std::initializer_list<const char*> keys) {
    if (!j.is_object()) return nullptr;
    for (const char* k : keys) {
        auto it = j.find(k);
        if (it != j.end() && !it->is_null()) return &*it;
    }
    return nullptr;
}

void Read(const json& j, std::initializer_list<const char*> keys, float& out) {
    if (const json* v = Find(j, keys); v && v->is_number()) out = v->get<float>();
}
void Read(const json& j, std::initializer_list<const char*> keys, bool& out) {
    if (const json* v = Find(j, keys); v && v->is_boolean()) out = v->get<bool>();
}
void Read(const json& j, std::initializer_list<const char*> keys, std::string& out) {
    if (const json* v = Find(j, keys); v && v->is_string()) out = v->get<std::string>();
}
void Read(const json& j, std::initializer_list<const char*> keys, glm::vec3& out) {
    const json* v = Find(j, keys);
    if (!v || !v->is_array() || v->size() < 3) return;
    for (int i = 0; i < 3; ++i) if (!(*v)[i].is_number()) return;
    out = {(*v)[0].get<float>(), (*v)[1].get<float>(), (*v)[2].get<float>()};
}
// Colours may be written as RGB or RGBA.
void Read(const json& j, std::initializer_list<const char*> keys, glm::vec4& out) {
    const json* v = Find(j, keys);
    if (!v || !v->is_array() || v->size() < 3) return;
    for (const auto& c : *v) if (!c.is_number()) return;
    out = {(*v)[0].get<float>(), (*v)[1].get<float>(), (*v)[2].get<float>(), v->size() > 3 ? (*v)[3].get<float>() : out.a};
}
template <typename Enum>
void ReadEnum(const json& j, std::initializer_list<const char*> keys, int count, Enum& out) {
    if (const json* v = Find(j, keys); v && v->is_number_integer()) {
        const int i = v->get<int>();
        if (i >= 0 && i < count) out = static_cast<Enum>(i);
    }
}

json Vec(const glm::vec3& v) { return json::array({v.x, v.y, v.z}); }
json Vec(const glm::vec4& v) { return json::array({v.x, v.y, v.z, v.w}); }

} // namespace

std::string ResolveAssetPath(const std::string& path) {
    if (path.empty() || path.rfind("Primitives/", 0) == 0) return path;
    std::error_code ec;
    if (fs::exists(path, ec)) return path;
    const std::string rel = path.front() == '/' ? path.substr(1) : path;
    if (fs::exists(rel, ec)) return rel;
    if (fs::exists("../" + rel, ec)) return "../" + rel;
    return path;
}

std::string EntityNameFromJson(const json& j, const std::string& fallback) {
    std::string name = fallback;
    Read(j, {"Tag", "name", "prefabName"}, name);
    return name;
}

json EntityToJson(const entt::registry& reg, entt::entity e) {
    json j = json::object();
    if (const auto* c = reg.try_get<TagComponent>(e)) {
        j["Tag"] = c->Tag;
        if (!c->Group.empty()) j["Group"] = c->Group;
    }
    if (const auto* c = reg.try_get<TransformComponent>(e))
        j["Transform"] = {{"Position", Vec(c->Position)}, {"Rotation", Vec(c->Rotation)}, {"Scale", Vec(c->Scale)}};
    if (const auto* c = reg.try_get<MeshRendererComponent>(e))
        j["MeshRenderer"] = {{"AssetPath", c->AssetPath}, {"BaseColor", Vec(c->BaseColor)}, {"Metallic", c->Metallic},
                             {"Roughness", c->Roughness}, {"Emissive", Vec(c->Emissive)}};
    if (const auto* c = reg.try_get<LightComponent>(e))
        j["Light"] = {{"Type", static_cast<int>(c->Type)}, {"Color", Vec(c->Color)}, {"Intensity", c->Intensity},
                      {"Range", c->Range}, {"InnerCutoffDeg", c->InnerCutoffDeg}, {"OuterCutoffDeg", c->OuterCutoffDeg}};
    if (const auto* c = reg.try_get<ParticleEmitterComponent>(e))
        j["ParticleEmitter"] = {{"Preset", static_cast<int>(c->Style)}, {"EmitRate", c->EmitRate}, {"Lifetime", c->Lifetime},
                                {"Speed", c->Speed}, {"PointSize", c->PointSize}, {"StartColor", Vec(c->StartColor)},
                                {"EndColor", Vec(c->EndColor)}, {"Active", c->Active}};
    if (const auto* c = reg.try_get<NavAgentComponent>(e))
        j["NavAgent"] = {{"Target", Vec(c->Target)}, {"MoveSpeed", c->MoveSpeed}, {"AvoidanceRadius", c->AvoidanceRadius},
                         {"AutoPatrol", c->AutoPatrol}};
    if (const auto* c = reg.try_get<AudioSourceComponent>(e))
        j["AudioSource"] = {{"AudioPath", c->AudioPath}, {"Volume", c->Volume}, {"MinDistance", c->MinDistance},
                            {"MaxDistance", c->MaxDistance}, {"Spatialize3D", c->Spatialize3D}, {"Loop", c->Loop},
                            {"PlayOnStart", c->PlayOnStart}};
    if (const auto* c = reg.try_get<AnimatorComponent>(e))
        j["Animator"] = {{"ActiveClip", c->ActiveClip}, {"BlendDuration", c->BlendDuration},
                         {"PlaybackSpeed", c->PlaybackSpeed}, {"Playing", c->Playing}};
    if (const auto* c = reg.try_get<RigidBodyComponent>(e))
        j["RigidBody"] = {{"Type", static_cast<int>(c->Type)}, {"HalfExtents", Vec(c->BoxHalfExtents)}, {"Mass", c->Mass},
                          {"Friction", c->Friction}, {"Restitution", c->Restitution}, {"GravityFactor", c->GravityFactor},
                          {"LockRotation", c->LockRotation}, {"IsSensor", c->IsSensor}};
    if (const auto* c = reg.try_get<ScriptComponent>(e))
        j["Script"] = {{"ScriptPath", c->ScriptPath}, {"Active", c->Active}};
    if (const auto* c = reg.try_get<CSharpScriptComponent>(e))
        j["CSharpScript"] = {{"AssemblyPath", c->AssemblyPath}, {"ClassName", c->ClassName}, {"Active", c->Active}};
    if (const auto* c = reg.try_get<CinemaCharacterComponent>(e))
        j["CinemaCharacter"] = {{"Role", c->Role}, {"SyncWithLiveServer", c->SyncWithLiveServer},
                                {"AllowLethalResolution", c->AllowLethalResolution}, {"Openness", c->Openness},
                                {"Conscientiousness", c->Conscientiousness}, {"Extraversion", c->Extraversion},
                                {"Agreeableness", c->Agreeableness}, {"Neuroticism", c->Neuroticism}};
    return j;
}

void RemoveSerializableComponents(entt::registry& reg, entt::entity e) {
    reg.remove<MeshRendererComponent, LightComponent, ParticleEmitterComponent, NavAgentComponent, AudioSourceComponent,
               AnimatorComponent, RigidBodyComponent, ScriptComponent, CSharpScriptComponent, CinemaCharacterComponent>(e);
}

void ApplyEntityJson(entt::registry& reg, entt::entity e, const json& j) {
    auto& tag = reg.get_or_emplace<TagComponent>(e);
    tag.Tag = EntityNameFromJson(j, tag.Tag);
    // In the older files the name lives in "name"/"prefabName" and "tag" is the category.
    Read(j, {"Group", "tag"}, tag.Group);

    auto& tc = reg.get_or_emplace<TransformComponent>(e);
    const json* t = Find(j, {"Transform", "transform"});
    const json& transform = t ? *t : j;
    Read(transform, {"Position", "position"}, tc.Position);
    Read(transform, {"Rotation", "rotation"}, tc.Rotation);
    Read(transform, {"Scale", "scale"}, tc.Scale);

    if (const json* m = Find(j, {"MeshRenderer", "meshRenderer", "mesh"})) {
        auto& c = reg.get_or_emplace<MeshRendererComponent>(e);
        Read(*m, {"AssetPath", "assetPath", "mesh"}, c.AssetPath);
        c.AssetPath = ResolveAssetPath(c.AssetPath);
        Read(*m, {"BaseColor", "baseColor", "albedo"}, c.BaseColor);
        Read(*m, {"Metallic", "metallic"}, c.Metallic);
        Read(*m, {"Roughness", "roughness"}, c.Roughness);
        Read(*m, {"Emissive", "emissive"}, c.Emissive);
        c.PendingUpload = !c.AssetPath.empty();
    }
    if (const json* m = Find(j, {"Light", "light"})) {
        auto& c = reg.get_or_emplace<LightComponent>(e);
        ReadEnum(*m, {"Type", "type"}, 2, c.Type);
        Read(*m, {"Color", "color"}, c.Color);
        Read(*m, {"Intensity", "intensity"}, c.Intensity);
        Read(*m, {"Range", "range"}, c.Range);
        Read(*m, {"InnerCutoffDeg"}, c.InnerCutoffDeg);
        Read(*m, {"OuterCutoffDeg"}, c.OuterCutoffDeg);
    }
    if (const json* m = Find(j, {"ParticleEmitter", "particles"})) {
        auto& c = reg.get_or_emplace<ParticleEmitterComponent>(e);
        ReadEnum(*m, {"Preset", "preset"}, 3, c.Style);
        Read(*m, {"EmitRate", "rate"}, c.EmitRate);
        Read(*m, {"Lifetime", "lifetime"}, c.Lifetime);
        Read(*m, {"Speed", "speed"}, c.Speed);
        Read(*m, {"PointSize", "size"}, c.PointSize);
        Read(*m, {"StartColor"}, c.StartColor);
        Read(*m, {"EndColor"}, c.EndColor);
        Read(*m, {"Active", "active"}, c.Active);
    }
    if (const json* m = Find(j, {"NavAgent", "navAgent"})) {
        auto& c = reg.get_or_emplace<NavAgentComponent>(e);
        Read(*m, {"Target", "target"}, c.Target);
        Read(*m, {"MoveSpeed", "speed"}, c.MoveSpeed);
        Read(*m, {"AvoidanceRadius", "avoidance"}, c.AvoidanceRadius);
        Read(*m, {"AutoPatrol", "autoPatrol"}, c.AutoPatrol);
    }
    if (const json* m = Find(j, {"AudioSource", "audioSource"})) {
        auto& c = reg.get_or_emplace<AudioSourceComponent>(e);
        Read(*m, {"AudioPath", "audioPath"}, c.AudioPath);
        c.AudioPath = ResolveAssetPath(c.AudioPath);
        Read(*m, {"Volume", "volume"}, c.Volume);
        Read(*m, {"MinDistance", "minDistance"}, c.MinDistance);
        Read(*m, {"MaxDistance", "maxDistance"}, c.MaxDistance);
        Read(*m, {"Spatialize3D", "spatialize3D"}, c.Spatialize3D);
        Read(*m, {"Loop", "loop"}, c.Loop);
        Read(*m, {"PlayOnStart", "playOnStart"}, c.PlayOnStart);
    }
    if (const json* m = Find(j, {"Animator", "animator"})) {
        auto& c = reg.get_or_emplace<AnimatorComponent>(e);
        Read(*m, {"ActiveClip", "activeClip"}, c.ActiveClip);
        Read(*m, {"BlendDuration", "blendDuration"}, c.BlendDuration);
        Read(*m, {"PlaybackSpeed", "playbackSpeed"}, c.PlaybackSpeed);
        Read(*m, {"Playing", "playing"}, c.Playing);
    }
    if (const json* m = Find(j, {"RigidBody", "rigidBody"})) {
        auto& c = reg.get_or_emplace<RigidBodyComponent>(e);
        ReadEnum(*m, {"Type", "type"}, 3, c.Type);
        Read(*m, {"HalfExtents", "halfExtents"}, c.BoxHalfExtents);
        Read(*m, {"Mass", "mass"}, c.Mass);
        Read(*m, {"Friction", "friction"}, c.Friction);
        Read(*m, {"Restitution", "restitution"}, c.Restitution);
        Read(*m, {"GravityFactor", "gravityFactor"}, c.GravityFactor);
        Read(*m, {"LockRotation", "lockRotation"}, c.LockRotation);
        Read(*m, {"IsSensor", "isSensor"}, c.IsSensor);
    }
    if (const json* m = Find(j, {"Script", "script", "luaScript"})) {
        auto& c = reg.get_or_emplace<ScriptComponent>(e);
        if (m->is_string()) c.ScriptPath = m->get<std::string>();
        Read(*m, {"ScriptPath", "path"}, c.ScriptPath);
        Read(*m, {"Active", "active"}, c.Active);
        c.ScriptPath = ResolveAssetPath(c.ScriptPath);
    }
    if (const json* m = Find(j, {"CSharpScript", "csharpScript"})) {
        auto& c = reg.get_or_emplace<CSharpScriptComponent>(e);
        Read(*m, {"AssemblyPath", "assembly"}, c.AssemblyPath);
        c.AssemblyPath = ResolveAssetPath(c.AssemblyPath);
        Read(*m, {"ClassName", "className"}, c.ClassName);
        Read(*m, {"Active", "active"}, c.Active);
    }
    if (const json* m = Find(j, {"CinemaCharacter", "cinemaCharacter"})) {
        auto& c = reg.get_or_emplace<CinemaCharacterComponent>(e);
        Read(*m, {"Role", "role"}, c.Role);
        Read(*m, {"SyncWithLiveServer"}, c.SyncWithLiveServer);
        Read(*m, {"AllowLethalResolution"}, c.AllowLethalResolution);
        Read(*m, {"Openness"}, c.Openness);
        Read(*m, {"Conscientiousness"}, c.Conscientiousness);
        Read(*m, {"Extraversion"}, c.Extraversion);
        Read(*m, {"Agreeableness"}, c.Agreeableness);
        Read(*m, {"Neuroticism"}, c.Neuroticism);
    }
}

json EnvironmentToJson(const SceneEnvironment& env) {
    return {{"ambientLight", Vec(env.AmbientLight)},
            {"directionalLight", {{"direction", Vec(env.LightDirection)}, {"color", Vec(env.LightColor)},
                                  {"intensity", env.LightIntensity}, {"castShadows", env.CastShadows}}}};
}

void ApplyEnvironmentJson(SceneEnvironment& env, const json& j) {
    Read(j, {"ambientLight"}, env.AmbientLight);
    if (const json* d = Find(j, {"directionalLight"})) {
        glm::vec3 dir = env.LightDirection;
        Read(*d, {"direction"}, dir);
        if (glm::length(dir) > 1e-4f) env.LightDirection = dir;
        Read(*d, {"color"}, env.LightColor);
        Read(*d, {"intensity"}, env.LightIntensity);
        Read(*d, {"castShadows"}, env.CastShadows);
    }
}

} // namespace BGE
