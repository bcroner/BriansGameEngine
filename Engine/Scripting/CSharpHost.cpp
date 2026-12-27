#include "CSharpHost.hpp"
#include "../ECS/Components.hpp"
#include <filesystem>
#include <algorithm>
#include <dlfcn.h>

namespace fs = std::filesystem;

namespace {
BGE::Scene* g_ActiveCSharpScene = nullptr;

void ApplyCSharpCrossFade(BGE::Scene* scene, entt::entity e, const char* clipName, float blendTime) {
    if (!scene || e == entt::null || !scene->Registry().valid(e) || !scene->Registry().all_of<BGE::AnimatorComponent>(e)) return;
    std::string clip = clipName ? clipName : "Walk";
    int nextIdx = (clip == "Idle" || clip == "idle" || clip == "1") ? 1 : 0;
    auto& an = scene->Registry().get<BGE::AnimatorComponent>(e);
    if (nextIdx != an.ClipIndex || !an.Playing) {
        an.PreviousClipIndex = an.ClipIndex;
        an.PreviousTime = an.CurrentTime;
        an.ClipIndex = nextIdx;
        an.ActiveClip = (nextIdx == 1) ? "Idle" : "Walk";
        an.CurrentTime = 0.0f;
        an.BlendDuration = std::max(0.01f, blendTime);
        an.BlendElapsed = 0.0f;
        an.Playing = true;
    }
}
} // namespace

#ifdef _WIN32
  #define BGE_C_API extern "C" __declspec(dllexport)
#else
  #define BGE_C_API extern "C" __attribute__((visibility("default")))
#endif

BGE_C_API void BGE_PlayAnimation(const char* entityName, const char* clipName, float blendTime) {
    if (!g_ActiveCSharpScene || !entityName) return;
    std::lock_guard<std::mutex> lock(g_ActiveCSharpScene->Mutex());
    auto e = g_ActiveCSharpScene->FindEntityByName(entityName);
    ApplyCSharpCrossFade(g_ActiveCSharpScene, e, clipName, blendTime);
}

BGE_C_API void BGE_PlayAnimationById(uint32_t entityId, const char* clipName, float blendTime) {
    if (!g_ActiveCSharpScene) return;
    std::lock_guard<std::mutex> lock(g_ActiveCSharpScene->Mutex());
    ApplyCSharpCrossFade(g_ActiveCSharpScene, entt::entity{entityId}, clipName, blendTime);
}

namespace BGE {

CSharpHost::CSharpHost(Scene& scene) : m_Scene(scene) {
    g_ActiveCSharpScene = &m_Scene;
    const char* roots[] = {
        "/usr/local/share/dotnet/host/fxr",
        "/opt/homebrew/share/dotnet/host/fxr",
        "/usr/share/dotnet/host/fxr"
    };
    for (const char* root : roots) {
        if (!fs::exists(root)) continue;
        for (const auto& entry : fs::directory_iterator(root)) {
            fs::path candidate = entry.path() / "libhostfxr.dylib";
            if (!fs::exists(candidate)) candidate = entry.path() / "libhostfxr.so";
            if (fs::exists(candidate)) {
                m_HostFxrLib = dlopen(candidate.c_str(), RTLD_LAZY);
                if (m_HostFxrLib) {
                    m_Status = "Found .NET SDK: " + entry.path().filename().string();
                    return;
                }
            }
        }
    }
    m_Status = ".NET SDK not found (install dotnet-sdk to enable C#)";
}

CSharpHost::~CSharpHost() {
    if (g_ActiveCSharpScene == &m_Scene) g_ActiveCSharpScene = nullptr;
    if (m_HostFxrLib) dlclose(m_HostFxrLib);
}

bool CSharpHost::InitializeRuntime(const std::string& runtimeConfigJson) {
    if (!m_HostFxrLib || !fs::exists(runtimeConfigJson)) return false;
    using init_fn = int(*)(const char*, const void*, void**);
    using get_del_fn = int(*)(void*, int, void**);
    auto initForConfig = reinterpret_cast<init_fn>(dlsym(m_HostFxrLib, "hostfxr_initialize_for_runtime_config"));
    auto getDelegate = reinterpret_cast<get_del_fn>(dlsym(m_HostFxrLib, "hostfxr_get_runtime_delegate"));
    if (!initForConfig || !getDelegate) return false;

    void* ctx = nullptr;
    if (initForConfig(runtimeConfigJson.c_str(), nullptr, &ctx) != 0 || !ctx) return false;
    if (getDelegate(ctx, 5, &m_LoadAssemblyFn) != 0 || !m_LoadAssemblyFn) return false;

    m_Ready = true;
    m_Status = "CoreCLR Active (" + runtimeConfigJson + ")";
    return true;
}

void CSharpHost::Update(float deltaTime) {
    if (!m_Ready || !m_LoadAssemblyFn) return;
    g_ActiveCSharpScene = &m_Scene;
    using load_and_get_fn = int(*)(const char*, const char*, const char*, const char*, void*, void**);
    using cs_update_fn = void(*)(float);
    auto loader = reinterpret_cast<load_and_get_fn>(m_LoadAssemblyFn);

    auto view = m_Scene.Registry().view<CSharpScriptComponent>();
    for (auto e : view) {
        auto& cs = view.get<CSharpScriptComponent>(e);
        if (!cs.Active || cs.AssemblyPath.empty() || !fs::exists(cs.AssemblyPath)) continue;

        void* fnPtr = nullptr;
        int rc = loader(cs.AssemblyPath.c_str(), cs.ClassName.c_str(), "OnUpdate", "UNMANAGED_CALLERS_ONLY", nullptr, &fnPtr);
        if (rc == 0 && fnPtr) {
            reinterpret_cast<cs_update_fn>(fnPtr)(deltaTime);
        }
    }
}

} // namespace BGE
