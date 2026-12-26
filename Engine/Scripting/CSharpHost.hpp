#pragma once
#include "../ECS/Scene.hpp"
#include <string>

namespace BGE {

class CSharpHost {
public:
    explicit CSharpHost(Scene& scene);
    ~CSharpHost();

    bool InitializeRuntime(const std::string& runtimeConfigJson);
    void Update(float deltaTime);
    bool IsRuntimeReady() const { return m_Ready; }
    const std::string& GetStatus() const { return m_Status; }

private:
    Scene& m_Scene;
    void* m_HostFxrLib = nullptr;
    void* m_LoadAssemblyFn = nullptr;
    bool m_Ready = false;
    std::string m_Status = "Idle";
};

} // namespace BGE
