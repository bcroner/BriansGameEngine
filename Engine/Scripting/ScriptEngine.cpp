#include "ScriptEngine.hpp"
#include "../ECS/Components.hpp"
#include "../Serialization/ComponentJson.hpp"
#include <fstream>
#include <regex>
#include <sstream>
#include <tuple>

namespace fs = std::filesystem;

namespace BGE {

ScriptEngine::ScriptEngine(Scene& scene)
    : m_Scene(scene), m_OwnedApi(std::make_unique<GameplayApi>(scene)), m_Api(*m_OwnedApi) { Bind(); }

ScriptEngine::ScriptEngine(Scene& scene, GameplayApi& api) : m_Scene(scene), m_Api(api) { Bind(); }

entt::entity ScriptEngine::ToEntity(const sol::object& o) {
    if (o.get_type() == sol::type::string) return m_Scene.FindEntityByName(o.as<std::string>());
    if (o.get_type() == sol::type::number) {
        const auto e = static_cast<entt::entity>(static_cast<uint32_t>(o.as<double>()));
        if (m_Scene.Registry().valid(e)) return e;
    }
    return entt::null;
}

void ScriptEngine::Bind() {
    m_Lua = std::make_unique<sol::state>();
    sol::state& lua = *m_Lua;
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table, sol::lib::coroutine, sol::lib::utf8);
    // Scripts load through the engine; these would read any file on disk.
    lua["dofile"] = sol::lua_nil;
    lua["loadfile"] = sol::lua_nil;

    lua.new_usertype<glm::vec3>("Vec3",
        sol::constructors<glm::vec3(), glm::vec3(float, float, float)>(),
        "x", &glm::vec3::x, "y", &glm::vec3::y, "z", &glm::vec3::z,
        "Length", [](const glm::vec3& v) { return glm::length(v); },
        "Normalized", [](const glm::vec3& v) { const float l = glm::length(v); return l > 1e-6f ? v / l : v; },
        sol::meta_function::addition, [](const glm::vec3& a, const glm::vec3& b) { return a + b; },
        sol::meta_function::subtraction, [](const glm::vec3& a, const glm::vec3& b) { return a - b; },
        sol::meta_function::multiplication, [](const glm::vec3& a, float s) { return a * s; });
    lua.new_usertype<TransformComponent>("TransformComponent", sol::no_constructor,
        "Position", &TransformComponent::Position, "Rotation", &TransformComponent::Rotation, "Scale", &TransformComponent::Scale);

    // Entities are passed around as numbers. Every function that takes one also accepts a name.
    auto id = [](sol::this_state s, entt::entity e) -> sol::object {
        if (e == entt::null) return sol::lua_nil;
        return sol::make_object(s, static_cast<uint32_t>(e));
    };
    auto fn = [&lua](const char* name, auto f) { lua.set_function(name, std::move(f)); };

    fn("SpawnEntity", [this, id](sol::this_state s, const std::string& n, sol::optional<float> x, sol::optional<float> y, sol::optional<float> z) {
        return id(s, m_Api.Spawn(n, {x.value_or(0.0f), y.value_or(0.0f), z.value_or(0.0f)}));
    });
    fn("InstantiatePrefab", sol::overload(
        [this, id](sol::this_state s, const std::string& p, float x, float y, float z) { return id(s, m_Api.InstantiatePrefab(p, {x, y, z})); },
        [this, id](sol::this_state s, const std::string& p, const glm::vec3& v) { return id(s, m_Api.InstantiatePrefab(p, v)); }));
    fn("DestroyEntity", [this](sol::object e) { m_Api.Destroy(ToEntity(e)); });
    fn("IsAlive", [this](sol::object e) { return m_Api.IsAlive(ToEntity(e)); });
    fn("FindEntityByName", [this, id](sol::this_state s, const std::string& n) { return id(s, m_Api.FindByName(n)); });
    fn("FindEntityByTag", [this, id](sol::this_state s, const std::string& t) { return id(s, m_Api.FindByTag(t)); });
    fn("CountEntitiesWithTag", [this](const std::string& t) { return m_Api.CountWithTag(t); });
    fn("GetName", [this](sol::object e) { return m_Api.Name(ToEntity(e)); });
    fn("GetTag", [this](sol::object e) { return m_Api.Tag(ToEntity(e)); });

    fn("GetPosition", [this](sol::object e) { return m_Api.Position(ToEntity(e)); });
    auto setPos = sol::overload(
        [this](sol::object e, float x, float y, float z) { m_Api.SetPosition(ToEntity(e), {x, y, z}); },
        [this](sol::object e, const glm::vec3& v) { m_Api.SetPosition(ToEntity(e), v); });
    lua.set_function("SetPosition", setPos);
    lua.set_function("SetEntityPosition", setPos); // older name
    fn("GetRotation", [this](sol::object e) { return m_Api.Rotation(ToEntity(e)); });
    fn("SetRotation", [this](sol::object e, float x, float y, float z) { m_Api.SetRotation(ToEntity(e), {x, y, z}); });
    fn("SetScale", [this](sol::object e, float x, float y, float z) { m_Api.SetScale(ToEntity(e), {x, y, z}); });
    fn("GetForward", [this](sol::object e) { return m_Api.Forward(ToEntity(e)); });
    fn("SetForward", [this](sol::object e, float x, float y, float z) { m_Api.SetForward(ToEntity(e), {x, y, z}); });
    fn("SetColor", [this](sol::object e, float r, float g, float b, sol::optional<float> a) { m_Api.SetColor(ToEntity(e), {r, g, b, a.value_or(1.0f)}); });

    fn("SetLinearVelocity", [this](sol::object e, float x, float y, float z) { m_Api.SetVelocity(ToEntity(e), {x, y, z}); });
    fn("GetLinearVelocity", [this](sol::object e) { return m_Api.Velocity(ToEntity(e)); });
    fn("ApplyImpulse", [this](sol::object e, float x, float y, float z) { m_Api.ApplyImpulse(ToEntity(e), {x, y, z}); });

    fn("PlayAnimation", [this](sol::object e, const std::string& clip, sol::optional<float> blend) {
        m_Api.PlayAnimation(ToEntity(e), clip, blend.value_or(0.25f));
    });
    fn("SpawnParticles", [this](const std::string& preset, const glm::vec3& p, sol::optional<int> n) { m_Api.SpawnParticles(preset, p, n.value_or(16)); });
    fn("PlaySound", [this](const std::string& path, const glm::vec3& p, sol::optional<float> v) { m_Api.PlaySound(path, p, v.value_or(1.0f)); });
    fn("PlayBeep", [this](float hz, float sec, const glm::vec3& p, sol::optional<float> v) { m_Api.PlayBeep(hz, sec, p, v.value_or(0.35f)); });

    fn("IsKeyDown", [this](const std::string& k) { return m_Api.KeyDown && m_Api.KeyDown(k); });
    fn("IsMouseDown", [this](int b) { return m_Api.MouseDown && m_Api.MouseDown(b); });
    fn("GetRemoteMove", [this]() {
        const RemoteInput r = m_Api.RemoteMove ? m_Api.RemoteMove() : RemoteInput{};
        return std::make_tuple(r.MoveX, r.MoveZ, r.Fire, r.Dash);
    });
    fn("ConsumeFireTvStrike", [this]() { return m_Api.RemoteStrike && m_Api.RemoteStrike(); });
    fn("EmitNarrativeEvent", [this](const std::string& type, const std::string& actor, const std::string& target, float mag) {
        if (m_Api.Narrative) m_Api.Narrative(type, actor, target, mag);
    });
    fn("NotifyCSharp", [this](const std::string& cls, const std::string& method, sol::optional<int> value) {
        if (CSharpNotifier) CSharpNotifier(cls, method, value.value_or(0));
    });
    fn("LoadScene", [this](const std::string& path) { m_Api.RequestLoadScene(path); });

    auto log = [this](sol::variadic_args args, sol::this_state s) {
        sol::state_view view(s);
        std::string line;
        for (auto a : args) {
            if (!line.empty()) line += "\t";
            line += view["tostring"](a.get<sol::object>()).get<std::string>();
        }
        m_Api.Log("[Lua] " + line);
    };
    lua.set_function("Log", log);
    lua.set_function("print", log);
}

void ScriptEngine::Reset() {
    std::lock_guard lock(m_Scene.Mutex());
    m_Instances.clear();
    m_Chunks.clear();
    Bind(); // a fresh state, so nothing leaks from the previous run
}

void ScriptEngine::Report(const std::string& message) { m_Api.Log("[Lua Error] " + message); }

ScriptEngine::Chunk& ScriptEngine::LoadChunk(const std::string& path) {
    auto [it, isNew] = m_Chunks.try_emplace(path);
    Chunk& c = it->second;
    if (!isNew && !m_CheckFiles) return c;

    std::error_code ec;
    const auto stamp = fs::last_write_time(path, ec);
    if (ec) {
        if (isNew) { c.Error = "cannot open " + path; c.Version = 1; }
        return c;
    }
    if (!isNew && c.Error.empty() && stamp == c.Modified) return c;
    if (!isNew && stamp == c.Modified) return c;

    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    c.Source = ss.str();
    c.Modified = stamp;
    c.Version++;
    c.Error.clear();
    static const std::regex callbacks(R"((^|\n)\s*(function\s+(OnStart|OnUpdate|OnTriggerEnter|OnDestroy)\s*\(|(OnStart|OnUpdate|OnTriggerEnter|OnDestroy)\s*=\s*function))");
    c.HasCallbacks = std::regex_search(c.Source, callbacks);
    if (!isNew) m_Api.Log("[Lua] Reloaded " + path);
    return c;
}

template <typename... Args>
void ScriptEngine::Call(Instance& inst, const char* what, const sol::protected_function& fn, Args&&... args) {
    if (!fn.valid() || inst.Failed) return;
    sol::protected_function_result res = fn(std::forward<Args>(args)...);
    if (res.valid()) return;
    sol::error err = res;
    inst.Failed = true; // stop this instance until the file is saved again
    Report(std::string(what) + ": " + err.what());
}

void ScriptEngine::SetContext(entt::entity e) {
    sol::state& lua = *m_Lua;
    lua["EntityId"] = static_cast<uint32_t>(e);
    lua["EntityName"] = m_Scene.Registry().get<TagComponent>(e).Tag;
    lua["Transform"] = &m_Scene.Registry().get<TransformComponent>(e);
}

ScriptEngine::Instance* ScriptEngine::Prepare(entt::entity e, const std::string& path) {
    Chunk& chunk = LoadChunk(path);
    Instance& inst = m_Instances[e];
    if (inst.Path == path && inst.Version == chunk.Version) return inst.Failed ? nullptr : &inst;

    inst = Instance{};
    inst.Path = path;
    inst.Version = chunk.Version;
    inst.Callbacks = chunk.HasCallbacks;
    if (!chunk.Error.empty()) { inst.Failed = true; Report(chunk.Error); return nullptr; }

    sol::load_result loaded = m_Lua->load(chunk.Source, "@" + path, sol::load_mode::text);
    if (!loaded.valid()) {
        sol::error err = loaded;
        inst.Failed = true;
        Report(err.what());
        return nullptr;
    }
    inst.Body = loaded.get<sol::protected_function>();
    if (!inst.Callbacks) return &inst;

    inst.Env = sol::environment(*m_Lua, sol::create, m_Lua->globals());
    sol::set_environment(inst.Env, inst.Body);
    SetContext(e);
    Call(inst, path.c_str(), inst.Body);
    if (inst.Failed) return nullptr;
    auto grab = [&](const char* n) {
        sol::object o = inst.Env.raw_get<sol::object>(n);
        return o.is<sol::function>() ? o.as<sol::protected_function>() : sol::protected_function();
    };
    inst.Start = grab("OnStart");
    inst.Update = grab("OnUpdate");
    inst.Trigger = grab("OnTriggerEnter");
    inst.Destroy = grab("OnDestroy");
    if (inst.Update.valid()) {
        lua_Debug info{};
        inst.Update.push();
        lua_getinfo(m_Lua->lua_state(), ">u", &info);
        inst.UpdateParams = info.nparams;
    }
    return &inst;
}

void ScriptEngine::Update(float deltaTime) {
    std::lock_guard lock(m_Scene.Mutex());
    m_ReloadTimer += deltaTime;
    m_CheckFiles = m_ReloadTimer >= 0.5f;
    if (m_CheckFiles) m_ReloadTimer = 0.0f;

    auto& reg = m_Scene.Registry();
    std::erase_if(m_Instances, [&](const auto& kv) { return !reg.valid(kv.first) || !reg.all_of<ScriptComponent>(kv.first); });
    (*m_Lua)["DeltaTime"] = deltaTime;

    // Scripts may spawn entities, so iterate over a copy. New ones start next frame.
    std::vector<entt::entity> entities;
    for (auto e : reg.view<TagComponent, TransformComponent, ScriptComponent>()) entities.push_back(e);
    std::sort(entities.begin(), entities.end(), [](auto a, auto b) { return entt::to_entity(a) < entt::to_entity(b); });

    for (auto e : entities) {
        if (!m_Api.IsAlive(e)) continue;
        const ScriptComponent sc = reg.get<ScriptComponent>(e);
        if (!sc.Active || sc.ScriptPath.empty()) continue;
        Instance* inst = Prepare(e, sc.ScriptPath);
        if (!inst) continue;
        SetContext(e);
        const auto id = static_cast<uint32_t>(e);
        if (!inst->Callbacks) { Call(*inst, sc.ScriptPath.c_str(), inst->Body); continue; }
        if (!inst->Started) { inst->Started = true; Call(*inst, "OnStart", inst->Start, id); }
        if (inst->UpdateParams <= 1) Call(*inst, "OnUpdate", inst->Update, deltaTime);
        else Call(*inst, "OnUpdate", inst->Update, id, deltaTime);
    }
}

void ScriptEngine::OnTriggerEnter(entt::entity self, entt::entity other) {
    std::lock_guard lock(m_Scene.Mutex());
    const auto it = m_Instances.find(self);
    if (it == m_Instances.end() || !it->second.Trigger.valid()) return;
    SetContext(self);
    Call(it->second, "OnTriggerEnter", it->second.Trigger, static_cast<uint32_t>(self), static_cast<uint32_t>(other));
}

void ScriptEngine::OnEntityDestroyed(entt::entity e) {
    std::lock_guard lock(m_Scene.Mutex());
    const auto it = m_Instances.find(e);
    if (it == m_Instances.end()) return;
    if (it->second.Destroy.valid()) {
        SetContext(e);
        Call(it->second, "OnDestroy", it->second.Destroy, static_cast<uint32_t>(e));
    }
    m_Instances.erase(it);
}

bool ScriptEngine::ExecuteSnippet(const std::string& luaCode, std::string* error) {
    // The scene lock also keeps the web server's thread out of the Lua state while a frame runs.
    std::lock_guard lock(m_Scene.Mutex());
    auto res = m_Lua->safe_script(luaCode, sol::script_pass_on_error, "=snippet", sol::load_mode::text);
    if (res.valid()) return true;
    if (error) { sol::error err = res; *error = err.what(); }
    return false;
}

} // namespace BGE
