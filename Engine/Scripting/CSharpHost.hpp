#pragma once
#include "../ECS/Scene.hpp"
#include "../Gameplay/GameplayApi.hpp"
#include <memory>
#include <string>

namespace BGE {

// Hosts .NET (CoreCLR) through hostfxr and runs C# behaviours. A game assembly includes
// Sandbox/CSharpScripts/BGE/Engine.cs, derives its classes from BGE.Behaviour, and builds with
// EnableDynamicLoading so that <name>.runtimeconfig.json sits next to <name>.dll.
class CSharpHost {
public:
    explicit CSharpHost(Scene& scene);
    CSharpHost(Scene& scene, GameplayApi& api);
    ~CSharpHost();

    // Starts the runtime. Called automatically the first time an active C# script is updated.
    bool InitializeRuntime(const std::string& runtimeConfigJson);
    void Update(float deltaTime);
    void OnTriggerEnter(entt::entity self, entt::entity other);
    void OnEntityDestroyed(entt::entity e);
    void Reset();
    void InvokeStatic(const std::string& className, const std::string& method, int value);

    bool IsRuntimeReady() const;
    const std::string& GetStatus() const;

private:
    struct Impl;
    std::unique_ptr<GameplayApi> m_OwnedApi;
    std::unique_ptr<Impl> m_Impl;
};

} // namespace BGE
