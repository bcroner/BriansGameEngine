#include "../AI/GenerativeGamingBridge.hpp"
#include "ScriptEngine.hpp"
#include "../ECS/Components.hpp"
#include <iostream>
#include <algorithm>

namespace BGE {

static int ResolveClipIndex(const std::string& clipName) {
    if (clipName == "Idle" || clipName == "idle" || clipName == "1") return 1;
    return 0;
}

static void TriggerCrossFade(Scene& scene, entt::entity e, const std::string& clipName, float blendTime) {
    if (e == entt::null || !scene.Registry().valid(e) || !scene.Registry().all_of<AnimatorComponent>(e)) return;
    auto& an = scene.Registry().get<AnimatorComponent>(e);
    int nextIdx = ResolveClipIndex(clipName);
    if (an.ActiveClip != clipName || !an.Playing) {
        an.PreviousClipIndex = an.ClipIndex;
        an.PreviousTime = an.CurrentTime;
        an.ClipIndex = nextIdx;
        an.ActiveClip = clipName;
        an.CurrentTime = 0.0f;
        an.BlendDuration = std::max(0.01f, blendTime);
        an.BlendElapsed = 0.0f;
        an.Playing = true;
    }
}

ScriptEngine::ScriptEngine(Scene& scene) : m_Scene(scene) {
    m_Lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string);

    m_Lua.new_usertype<glm::vec3>("Vec3",
        sol::constructors<glm::vec3(), glm::vec3(float, float, float)>(),
        "x", &glm::vec3::x,
        "y", &glm::vec3::y,
        "z", &glm::vec3::z
    );

    m_Lua.new_usertype<TransformComponent>("Transform",
        "Position", &TransformComponent::Position,
        "Rotation", &TransformComponent::Rotation,
        "Scale", &TransformComponent::Scale
    );

    m_Lua.set_function("SetEntityPosition", [this](const std::string& name, float x, float y, float z) {
        std::lock_guard<std::mutex> lock(m_Scene.Mutex());
        auto e = m_Scene.FindEntityByName(name);
        if (e != entt::null && m_Scene.Registry().all_of<TransformComponent>(e)) {
            m_Scene.Registry().get<TransformComponent>(e).Position = {x, y, z};
        }
    });

    m_Lua.set_function("PlayAnimation", sol::overload(
        [this](const std::string& entityName, const std::string& clipName, float blendTime) {
            std::lock_guard<std::mutex> lock(m_Scene.Mutex());
            TriggerCrossFade(m_Scene, m_Scene.FindEntityByName(entityName), clipName, blendTime);
        },
        [this](const std::string& entityName, const std::string& clipName) {
            std::lock_guard<std::mutex> lock(m_Scene.Mutex());
            TriggerCrossFade(m_Scene, m_Scene.FindEntityByName(entityName), clipName, 0.25f);
        },
        [this](uint32_t entityId, const std::string& clipName, float blendTime) {
            std::lock_guard<std::mutex> lock(m_Scene.Mutex());
            TriggerCrossFade(m_Scene, entt::entity{entityId}, clipName, blendTime);
        }
    ));
}

void ScriptEngine::Update(float deltaTime) {
    m_Lua["DeltaTime"] = deltaTime;
    auto view = m_Scene.Registry().view<TagComponent, TransformComponent, ScriptComponent>();
    for (auto entity : view) {
        auto& sc = view.get<ScriptComponent>(entity);
        if (!sc.Active || sc.ScriptPath.empty()) continue;

        m_Lua["EntityId"] = static_cast<uint32_t>(entity);
        m_Lua["EntityName"] = view.get<TagComponent>(entity).Tag;
        m_Lua["Transform"] = &view.get<TransformComponent>(entity);
        auto res = m_Lua.safe_script_file(sc.ScriptPath, sol::script_pass_on_error);
        if (!res.valid()) {
            sol::error err = res;
            std::cerr << "[Lua Error] " << err.what() << "\n";
            sc.Active = false;
        }
    }
}

bool ScriptEngine::ExecuteSnippet(const std::string& luaCode) {
    auto res = m_Lua.safe_script(luaCode, sol::script_pass_on_error);
    return res.valid();
}

} // namespace BGE
