#pragma once
#include "../ECS/Scene.hpp"
#include "../Gameplay/GameplayApi.hpp"
#include <sol/sol.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace BGE {

// Runs Lua 5.4 gameplay scripts. Two styles are supported:
//
//   Callbacks   - the file defines OnStart(entity), OnUpdate(entity, dt) or OnUpdate(dt),
//                 OnTriggerEnter(entity, other) and/or OnDestroy(entity). The file body runs once
//                 per entity and each entity gets its own variables.
//   Per-frame   - a file with none of those is run top to bottom every frame, sharing globals
//                 between entities (Sandbox/FractalCosmos and Sandbox/Crystals work this way).
//
// EntityId, EntityName, Transform and DeltaTime are set before every call. Saving a script while
// the game runs reloads it.
class ScriptEngine {
public:
    explicit ScriptEngine(Scene& scene);
    ScriptEngine(Scene& scene, GameplayApi& api);

    void Update(float deltaTime);
    void OnTriggerEnter(entt::entity self, entt::entity other);
    void OnEntityDestroyed(entt::entity e);
    void Reset();   // forget all script instances and globals (Play pressed, scene changed)

    bool ExecuteSnippet(const std::string& luaCode, std::string* error = nullptr);

    // Set by the host so Lua can call static C# methods through NotifyCSharp(class, method, value).
    std::function<void(const std::string& cls, const std::string& method, int value)> CSharpNotifier;

private:
    struct Chunk {
        std::string Source, Error;
        std::filesystem::file_time_type Modified{};
        bool HasCallbacks = false;
        int Version = 0;
    };
    struct Instance {
        std::string Path;
        int Version = -1;
        bool Failed = false, Started = false, Callbacks = false;
        int UpdateParams = 2;
        sol::environment Env;
        sol::protected_function Body, Start, Update, Trigger, Destroy;
    };

    void Bind();
    Chunk& LoadChunk(const std::string& path);
    Instance* Prepare(entt::entity e, const std::string& path);
    void SetContext(entt::entity e);
    entt::entity ToEntity(const sol::object& o);
    template <typename... Args>
    void Call(Instance& inst, const char* what, const sol::protected_function& fn, Args&&... args);
    void Report(const std::string& message);

    Scene& m_Scene;
    std::unique_ptr<GameplayApi> m_OwnedApi;
    GameplayApi& m_Api;
    std::unique_ptr<sol::state> m_Lua;
    std::unordered_map<std::string, Chunk> m_Chunks;
    std::unordered_map<entt::entity, Instance> m_Instances;
    float m_ReloadTimer = 0.0f;
    bool m_CheckFiles = true;
};

} // namespace BGE
