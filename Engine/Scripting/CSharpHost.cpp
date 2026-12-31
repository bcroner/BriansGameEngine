#include "CSharpHost.hpp"
#include "../ECS/Components.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #define BGE_CORECLR_CALL __stdcall
#else
    #include <dlfcn.h>
    #define BGE_CORECLR_CALL
#endif

namespace fs = std::filesystem;

namespace BGE {

namespace {

#ifdef _WIN32
using host_char = wchar_t;
void* OpenLibrary(const fs::path& p) { return LoadLibraryW(p.c_str()); }
void* FindSymbol(void* lib, const char* name) { return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib), name)); }
constexpr const char* kHostFxrName = "hostfxr.dll";
#else
using host_char = char;
void* OpenLibrary(const fs::path& p) { return dlopen(p.c_str(), RTLD_LAZY | RTLD_LOCAL); }
void* FindSymbol(void* lib, const char* name) { return dlsym(lib, name); }
    #ifdef __APPLE__
constexpr const char* kHostFxrName = "libhostfxr.dylib";
    #else
constexpr const char* kHostFxrName = "libhostfxr.so";
    #endif
#endif
using host_string = std::basic_string<host_char>;
host_string Host(const std::string& s) { return fs::path(s).native(); }

std::vector<int> ParseVersion(const std::string& s) {
    std::vector<int> v;
    for (size_t i = 0; i < s.size() && v.size() < 3;) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) { ++i; continue; }
        v.push_back(std::atoi(s.c_str() + i));
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    }
    return v;
}

// Newest hostfxr among the usual install locations.
fs::path FindHostFxr(std::string& version) {
    std::vector<fs::path> roots;
    if (const char* r = std::getenv("DOTNET_ROOT")) roots.emplace_back(r);
#ifdef _WIN32
    if (const char* r = std::getenv("ProgramFiles")) roots.emplace_back(fs::path(r) / "dotnet");
#else
    if (const char* h = std::getenv("HOME")) roots.emplace_back(fs::path(h) / ".dotnet");
    for (const char* r : {"/usr/local/share/dotnet", "/opt/homebrew/share/dotnet", "/opt/homebrew/opt/dotnet/libexec",
                          "/usr/share/dotnet", "/usr/lib/dotnet", "/usr/lib64/dotnet", "/usr/local/opt/dotnet/libexec"}) roots.emplace_back(r);
#endif
    for (const auto& root : roots) {
        std::error_code ec;
        fs::path best;
        std::string bestName;
        for (const auto& entry : fs::directory_iterator(root / "host" / "fxr", ec)) {
            const std::string name = entry.path().filename().string();
            if (!fs::exists(entry.path() / kHostFxrName, ec)) continue;
            if (best.empty() || ParseVersion(name) > ParseVersion(bestName)) { best = entry.path() / kHostFxrName; bestName = name; }
        }
        if (!best.empty()) { version = bestName; return best; }
    }
    return {};
}

// Functions handed to managed code. The layout must match BGE.Engine.NativeApi in Engine.cs.
GameplayApi* g_Api = nullptr;
struct Float3 { float x, y, z; };
glm::vec3 V(const Float3& f) { return {f.x, f.y, f.z}; }
Float3 F(const glm::vec3& v) { return {v.x, v.y, v.z}; }
entt::entity E(uint32_t id) {
    const auto e = static_cast<entt::entity>(id);
    return g_Api && g_Api->GetScene().Registry().valid(e) ? e : entt::entity{entt::null};
}
std::string S(const char* s) { return s ? std::string(s) : std::string(); }

struct NativeApi {
    int32_t Size;
    void (*Log)(const char*);
    int32_t (*KeyDown)(const char*);
    int32_t (*MouseDown)(int32_t);
    void (*GetPosition)(uint32_t, Float3*);
    void (*SetPosition)(uint32_t, Float3);
    void (*GetForward)(uint32_t, Float3*);
    void (*SetForward)(uint32_t, Float3);
    void (*GetVelocity)(uint32_t, Float3*);
    void (*SetVelocity)(uint32_t, Float3);
    void (*ApplyImpulse)(uint32_t, Float3);
    uint32_t (*Spawn)(const char*, Float3);
    uint32_t (*InstantiatePrefab)(const char*, Float3);
    void (*Destroy)(uint32_t);
    uint32_t (*FindByName)(const char*);
    uint32_t (*FindByTag)(const char*);
    int32_t (*CountWithTag)(const char*);
    int32_t (*GetTag)(uint32_t, char*, int32_t);
    void (*PlayAnimation)(uint32_t, const char*, float);
    void (*SpawnParticles)(const char*, Float3, int32_t);
    void (*PlaySound)(const char*, Float3, float);
    void (*PlayBeep)(float, float, Float3, float);
    void (*LoadScene)(const char*);
    void (*EmitNarrative)(const char*, const char*, const char*, float);
    void (*GetRemote)(Float3*, int32_t*, int32_t*);
    int32_t (*ConsumeStrike)();
};

const NativeApi& Table() {
    static const NativeApi t{
        static_cast<int32_t>(sizeof(NativeApi)),
        [](const char* m) { if (g_Api) g_Api->Log("[C#] " + S(m)); },
        [](const char* k) -> int32_t { return g_Api && g_Api->KeyDown && g_Api->KeyDown(S(k)); },
        [](int32_t b) -> int32_t { return g_Api && g_Api->MouseDown && g_Api->MouseDown(b); },
        [](uint32_t e, Float3* o) { *o = g_Api ? F(g_Api->Position(E(e))) : Float3{}; },
        [](uint32_t e, Float3 v) { if (g_Api) g_Api->SetPosition(E(e), V(v)); },
        [](uint32_t e, Float3* o) { *o = g_Api ? F(g_Api->Forward(E(e))) : Float3{}; },
        [](uint32_t e, Float3 v) { if (g_Api) g_Api->SetForward(E(e), V(v)); },
        [](uint32_t e, Float3* o) { *o = g_Api ? F(g_Api->Velocity(E(e))) : Float3{}; },
        [](uint32_t e, Float3 v) { if (g_Api) g_Api->SetVelocity(E(e), V(v)); },
        [](uint32_t e, Float3 v) { if (g_Api) g_Api->ApplyImpulse(E(e), V(v)); },
        [](const char* n, Float3 p) -> uint32_t { return static_cast<uint32_t>(g_Api ? g_Api->Spawn(S(n), V(p)) : entt::entity{entt::null}); },
        [](const char* n, Float3 p) -> uint32_t { return static_cast<uint32_t>(g_Api ? g_Api->InstantiatePrefab(S(n), V(p)) : entt::entity{entt::null}); },
        [](uint32_t e) { if (g_Api) g_Api->Destroy(E(e)); },
        [](const char* n) -> uint32_t { return static_cast<uint32_t>(g_Api ? g_Api->FindByName(S(n)) : entt::entity{entt::null}); },
        [](const char* n) -> uint32_t { return static_cast<uint32_t>(g_Api ? g_Api->FindByTag(S(n)) : entt::entity{entt::null}); },
        [](const char* n) -> int32_t { return g_Api ? g_Api->CountWithTag(S(n)) : 0; },
        [](uint32_t e, char* buf, int32_t cap) -> int32_t {
            const std::string t = g_Api ? g_Api->Tag(E(e)) : std::string();
            const int32_t n = std::min<int32_t>(static_cast<int32_t>(t.size()), cap);
            std::copy_n(t.data(), n, buf);
            return n;
        },
        [](uint32_t e, const char* c, float b) { if (g_Api) g_Api->PlayAnimation(E(e), S(c), b); },
        [](const char* p, Float3 v, int32_t n) { if (g_Api) g_Api->SpawnParticles(S(p), V(v), n); },
        [](const char* p, Float3 v, float vol) { if (g_Api) g_Api->PlaySound(S(p), V(v), vol); },
        [](float hz, float sec, Float3 v, float vol) { if (g_Api) g_Api->PlayBeep(hz, sec, V(v), vol); },
        [](const char* p) { if (g_Api) g_Api->RequestLoadScene(S(p)); },
        [](const char* t, const char* a, const char* g, float m) { if (g_Api && g_Api->Narrative) g_Api->Narrative(S(t), S(a), S(g), m); },
        [](Float3* mv, int32_t* fire, int32_t* dash) {
            const RemoteInput r = g_Api && g_Api->RemoteMove ? g_Api->RemoteMove() : RemoteInput{};
            *mv = {r.MoveX, 0.0f, r.MoveZ}; *fire = r.Fire; *dash = r.Dash;
        },
        []() -> int32_t { return g_Api && g_Api->RemoteStrike && g_Api->RemoteStrike(); }
    };
    return t;
}

using load_fn = int(BGE_CORECLR_CALL*)(const host_char*, const host_char*, const host_char*, const host_char*, void*, void**);

} // namespace

struct CSharpHost::Impl {
    // Entry points exported by BGE.Engine in each game assembly.
    struct Assembly {
        bool Loaded = false;
        void(BGE_CORECLR_CALL* Initialize)(const NativeApi*) = nullptr;
        int32_t(BGE_CORECLR_CALL* Create)(uint32_t, const char*) = nullptr;
        void(BGE_CORECLR_CALL* Update)(uint32_t, float) = nullptr;
        void(BGE_CORECLR_CALL* Trigger)(uint32_t, uint32_t) = nullptr;
        void(BGE_CORECLR_CALL* Destroy)(uint32_t) = nullptr;
        void(BGE_CORECLR_CALL* Reset)() = nullptr;
        int32_t(BGE_CORECLR_CALL* InvokeStatic)(const char*, const char*, int32_t) = nullptr;
    };
    struct Instance { std::string Path, Class; bool Ok = false; };

    Impl(Scene& s, GameplayApi& a) : scene(s), api(a) {}
    Scene& scene;
    GameplayApi& api;
    void* hostfxr = nullptr;
    load_fn load = nullptr;
    bool ready = false;
    std::string status = "Idle";
    std::unordered_map<std::string, Assembly> assemblies;
    std::unordered_map<entt::entity, Instance> instances;
    std::unordered_set<std::string> reported;

    void ReportOnce(const std::string& m) { if (reported.insert(m).second) api.Log("[C# Error] " + m); }

    Assembly* Load(const std::string& path) {
        auto [it, isNew] = assemblies.try_emplace(path);
        Assembly& a = it->second;
        if (!isNew) return a.Loaded ? &a : nullptr;
        const fs::path full = fs::absolute(path);
        const host_string file = full.native();
        const host_string type = Host("BGE.Engine, " + full.stem().string());
        const auto* unmanagedOnly = reinterpret_cast<const host_char*>(static_cast<intptr_t>(-1)); // UNMANAGEDCALLERSONLY_METHOD
        auto bind = [&](const char* name, auto& out) {
            void* p = nullptr;
            const int rc = load(file.c_str(), type.c_str(), Host(name).c_str(), unmanagedOnly, nullptr, &p);
            out = reinterpret_cast<std::remove_reference_t<decltype(out)>>(p);
            return rc == 0 && p;
        };
        a.Loaded = bind("Initialize", a.Initialize) && bind("Create", a.Create) && bind("Update", a.Update) && bind("Trigger", a.Trigger)
                && bind("DestroyInstance", a.Destroy) && bind("ResetAll", a.Reset) && bind("InvokeStatic", a.InvokeStatic);
        if (!a.Loaded) { ReportOnce(path + " does not contain BGE.Engine (include Sandbox/CSharpScripts/BGE/Engine.cs in the project)"); return nullptr; }
        a.Initialize(&Table());
        return &a;
    }

    Assembly* For(entt::entity e) {
        const auto it = instances.find(e);
        return it != instances.end() && it->second.Ok ? Load(it->second.Path) : nullptr;
    }
};

CSharpHost::CSharpHost(Scene& scene) : m_OwnedApi(std::make_unique<GameplayApi>(scene)) {
    m_Impl = std::make_unique<Impl>(scene, *m_OwnedApi);
    std::string version;
    m_Impl->status = FindHostFxr(version).empty() ? ".NET not found (install the .NET 8 SDK to use C# scripts)" : "Found .NET " + version;
}

CSharpHost::CSharpHost(Scene& scene, GameplayApi& api) : m_Impl(std::make_unique<Impl>(scene, api)) {
    std::string version;
    m_Impl->status = FindHostFxr(version).empty() ? ".NET not found (install the .NET 8 SDK to use C# scripts)" : "Found .NET " + version;
}

CSharpHost::~CSharpHost() {
    // CoreCLR cannot be unloaded, so hostfxr stays mapped until the process exits.
    if (g_Api == &m_Impl->api) g_Api = nullptr;
}

bool CSharpHost::IsRuntimeReady() const { return m_Impl->ready; }
const std::string& CSharpHost::GetStatus() const { return m_Impl->status; }

bool CSharpHost::InitializeRuntime(const std::string& runtimeConfigJson) {
    if (m_Impl->ready) return true;
    auto fail = [&](const std::string& why) { m_Impl->status = why; m_Impl->ReportOnce(why); return false; };

    std::string version;
    const fs::path lib = FindHostFxr(version);
    if (lib.empty()) return fail(".NET not found (install the .NET 8 SDK to use C# scripts)");
    if (!fs::exists(runtimeConfigJson)) return fail("Missing " + runtimeConfigJson + " (build the project with EnableDynamicLoading)");
    if (!m_Impl->hostfxr) m_Impl->hostfxr = OpenLibrary(lib);
    if (!m_Impl->hostfxr) return fail("Could not load " + lib.string());

    using init_fn = int(BGE_CORECLR_CALL*)(const host_char*, const void*, void**);
    using delegate_fn = int(BGE_CORECLR_CALL*)(void*, int, void**);
    using close_fn = int(BGE_CORECLR_CALL*)(void*);
    // hostfxr itself uses cdecl on Windows; on x64 every convention is the same.
    const auto init = reinterpret_cast<init_fn>(FindSymbol(m_Impl->hostfxr, "hostfxr_initialize_for_runtime_config"));
    const auto getDelegate = reinterpret_cast<delegate_fn>(FindSymbol(m_Impl->hostfxr, "hostfxr_get_runtime_delegate"));
    const auto close = reinterpret_cast<close_fn>(FindSymbol(m_Impl->hostfxr, "hostfxr_close"));
    if (!init || !getDelegate || !close) return fail("hostfxr " + version + " is missing required functions");

    void* ctx = nullptr;
    const int rc = init(Host(fs::absolute(runtimeConfigJson).string()).c_str(), nullptr, &ctx);
    if (rc < 0 || rc > 2 || !ctx) { // 1 and 2 mean the runtime was already running
        if (ctx) close(ctx);
        return fail(".NET could not start (hostfxr error " + std::to_string(rc) + "); is the required runtime version installed?");
    }
    void* fn = nullptr;
    constexpr int kLoadAssemblyAndGetFunctionPointer = 5;
    const int drc = getDelegate(ctx, kLoadAssemblyAndGetFunctionPointer, &fn);
    close(ctx);
    if (drc != 0 || !fn) return fail(".NET could not start (delegate error " + std::to_string(drc) + ")");

    m_Impl->load = reinterpret_cast<load_fn>(fn);
    m_Impl->ready = true;
    m_Impl->status = "Running .NET (host " + version + ")";
    return true;
}

void CSharpHost::Update(float deltaTime) {
    std::lock_guard lock(m_Impl->scene.Mutex());
    auto& reg = m_Impl->scene.Registry();
    std::vector<entt::entity> entities;
    for (auto e : reg.view<CSharpScriptComponent>()) entities.push_back(e);
    if (entities.empty()) return;
    std::sort(entities.begin(), entities.end(), [](auto a, auto b) { return entt::to_entity(a) < entt::to_entity(b); });
    g_Api = &m_Impl->api;

    for (auto e : entities) {
        if (!m_Impl->api.IsAlive(e)) continue;
        const CSharpScriptComponent cs = reg.get<CSharpScriptComponent>(e);
        if (!cs.Active || cs.AssemblyPath.empty()) continue;
        if (!fs::exists(cs.AssemblyPath)) { m_Impl->ReportOnce("Missing " + cs.AssemblyPath + " (run dotnet build on its project)"); continue; }
        if (!m_Impl->ready && !InitializeRuntime(fs::path(cs.AssemblyPath).replace_extension(".runtimeconfig.json").string())) return;

        auto& inst = m_Impl->instances[e];
        if (inst.Path != cs.AssemblyPath || inst.Class != cs.ClassName) {
            if (auto* old = m_Impl->For(e)) old->Destroy(static_cast<uint32_t>(e));
            inst = {cs.AssemblyPath, cs.ClassName, false};
            if (auto* a = m_Impl->Load(cs.AssemblyPath)) inst.Ok = a->Create(static_cast<uint32_t>(e), cs.ClassName.c_str()) != 0;
        }
        if (inst.Ok) if (auto* a = m_Impl->Load(cs.AssemblyPath)) a->Update(static_cast<uint32_t>(e), deltaTime);
    }
}

void CSharpHost::OnTriggerEnter(entt::entity self, entt::entity other) {
    if (auto* a = m_Impl->For(self)) a->Trigger(static_cast<uint32_t>(self), static_cast<uint32_t>(other));
}

void CSharpHost::OnEntityDestroyed(entt::entity e) {
    if (auto* a = m_Impl->For(e)) a->Destroy(static_cast<uint32_t>(e));
    m_Impl->instances.erase(e);
}

void CSharpHost::Reset() {
    for (auto& [path, a] : m_Impl->assemblies) if (a.Loaded) a.Reset();
    m_Impl->instances.clear();
    m_Impl->reported.clear();
}

void CSharpHost::InvokeStatic(const std::string& className, const std::string& method, int value) {
    for (auto& [path, a] : m_Impl->assemblies) if (a.Loaded && a.InvokeStatic(className.c_str(), method.c_str(), value)) return;
}

} // namespace BGE
