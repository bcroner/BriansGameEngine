// Headless checks of the engine core. Run from the repository root.
#include "AI/NavMeshSystem.hpp"
#include "AI/SceneCommands.hpp"
#include "ECS/Components.hpp"
#include "Export/GameExporter.hpp"
#include "Gameplay/PlaySession.hpp"
#include "Net/LocalHttp.hpp"
#include "Scripting/AIBridgeServer.hpp"
#include "Serialization/ComponentJson.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "Serialization/PrefabSystem.hpp"
#include "Serialization/SceneSerializer.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <thread>

using namespace BGE;
namespace fs = std::filesystem;

namespace {

fs::path Temp(const std::string& name) {
    const fs::path dir = fs::temp_directory_path() / "bge_engine_test";
    fs::create_directories(dir);
    return dir / name;
}
void Write(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary | std::ios::trunc) << text; }
bool Near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }
bool Near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f) { return glm::length(a - b) <= eps; }
constexpr float kDt = 1.0f / 60.0f;

entt::entity AddScripted(Scene& s, const std::string& name, const std::string& file, const std::string& lua) {
    const fs::path p = Temp(file);
    Write(p, lua);
    const auto e = s.CreateEntity(name);
    s.Registry().emplace<ScriptComponent>(e).ScriptPath = p.string();
    return e;
}

void Populate(Scene& s) {
    auto& r = s.Registry();
    const auto e = s.CreateEntity("Everything");
    r.get<TagComponent>(e).Group = "Enemy";
    r.get<TransformComponent>(e) = {{1, 2, 3}, {10, 20, 30}, {1, 2, 0.5f}};
    auto& m = r.emplace<MeshRendererComponent>(e);
    m.AssetPath = "Primitives/Sphere"; m.BaseColor = {0.1f, 0.2f, 0.3f, 0.4f}; m.Metallic = 0.9f; m.Roughness = 0.11f; m.Emissive = {1, 2, 3};
    auto& l = r.emplace<LightComponent>(e);
    l.Type = LightComponent::LightType::Spot; l.Color = {0.5f, 0.6f, 0.7f}; l.Intensity = 9; l.Range = 21; l.InnerCutoffDeg = 11; l.OuterCutoffDeg = 33;
    auto& p = r.emplace<ParticleEmitterComponent>(e);
    p.Style = ParticleEmitterComponent::Preset::Sparks; p.EmitRate = 12; p.Lifetime = 3; p.Speed = 4; p.PointSize = 5; p.Active = false;
    auto& n = r.emplace<NavAgentComponent>(e);
    n.Target = {7, 8, 9}; n.MoveSpeed = 6; n.AvoidanceRadius = 2; n.AutoPatrol = false;
    auto& a = r.emplace<AudioSourceComponent>(e);
    a.AudioPath = "a.wav"; a.Volume = 0.25f; a.MinDistance = 3; a.MaxDistance = 44; a.Spatialize3D = false; a.Loop = false; a.PlayOnStart = false;
    auto& an = r.emplace<AnimatorComponent>(e);
    an.ActiveClip = "Run"; an.BlendDuration = 0.7f; an.PlaybackSpeed = 1.5f; an.Playing = false;
    auto& rb = r.emplace<RigidBodyComponent>(e);
    rb.Type = RigidBodyComponent::BodyType::Kinematic; rb.BoxHalfExtents = {2, 3, 4}; rb.Mass = 12; rb.Friction = 0.1f; rb.Restitution = 0.2f; rb.GravityFactor = 0.5f; rb.LockRotation = true; rb.IsSensor = true;
    r.emplace<ScriptComponent>(e, ScriptComponent{"s.lua", false});
    r.emplace<CSharpScriptComponent>(e, CSharpScriptComponent{"g.dll", "A.B", false});
    auto& c = r.emplace<CinemaCharacterComponent>(e);
    c.Role = "antagonist"; c.Openness = 0.9f; c.SyncWithLiveServer = false;
}

void TestSceneRoundTrip() {
    Scene a("Level"), b;
    Populate(a);
    a.Environment().LightIntensity = 2.5f;
    a.Environment().CastShadows = false;
    TerrainSystem ta(16, 20.0f), tb;
    ta.Sculpt({0, 0, 0}, 5.0f, 1.0f);
    ta.ScatterFoliage(5);
    const auto file = Temp("scene.bge.json").string();
    assert(SceneSerializer(a, &ta).SerializeToJSON(file));

    b.CreateEntity("WasHereBefore");
    assert(SceneSerializer(b, &tb).DeserializeFromJSON(file));
    assert(b.FindEntityByName("WasHereBefore") == entt::null); // loading replaces the scene
    const auto e = b.FindEntityByName("Everything");
    assert(e != entt::null);
    // Comparing the JSON covers every saved field; spot checks make sure fields are really in it.
    assert(EntityToJson(a.Registry(), a.FindEntityByName("Everything")) == EntityToJson(b.Registry(), e));
    assert(EntityToJson(b.Registry(), e).size() == 13);
    const auto& rb = b.Registry().get<RigidBodyComponent>(e);
    assert(rb.Type == RigidBodyComponent::BodyType::Kinematic && Near(rb.Mass, 12) && rb.IsSensor && !rb.Initialized);
    assert(Near(b.Registry().get<LightComponent>(e).OuterCutoffDeg, 33));
    assert(Near(b.Registry().get<MeshRendererComponent>(e).Roughness, 0.11f));
    assert(b.GetName() == "Level" && Near(b.Environment().LightIntensity, 2.5f) && !b.Environment().CastShadows);
    assert(tb.HasRelief() && ta.ToJson() == tb.ToJson());
}

void TestBadFiles() {
    Scene s;
    s.CreateEntity("Keep");
    SceneSerializer io(s);
    Write(Temp("broken.json"), "{ \"Entities\": [ {");
    assert(!io.DeserializeFromJSON(Temp("broken.json").string()) && !io.GetError().empty());
    assert(!io.DeserializeFromJSON(Temp("missing.json").string()));
    Write(Temp("list.json"), "[1,2,3]");
    assert(!io.DeserializeFromJSON(Temp("list.json").string()));
    assert(s.FindEntityByName("Keep") != entt::null); // a failed load changes nothing
    // Wrong types inside a valid file fall back to defaults.
    Write(Temp("types.json"), R"({"Entities":[{"Tag":5,"Transform":{"Position":"x","Scale":[1]},"RigidBody":{"Type":99,"Mass":"heavy"}}, 7]})");
    assert(io.DeserializeFromJSON(Temp("types.json").string()));
    const auto e = s.FindEntityByName("Entity");
    assert(e != entt::null && s.Registry().get<RigidBodyComponent>(e).Type == RigidBodyComponent::BodyType::Dynamic);
}

void TestSandboxScenesLoad() {
    int scenes = 0;
    for (const auto& f : fs::recursive_directory_iterator("Sandbox")) {
        const std::string name = f.path().filename().string();
        Scene s;
        if (name.ends_with(".bge.json")) {
            SceneSerializer io(s);
            assert(io.DeserializeFromJSON(f.path().string()));
            const auto floor = s.FindEntityByName("ArenaFloor");
            assert(floor != entt::null && Near(s.Registry().get<TransformComponent>(floor).Scale.x, 38.0f));
            const auto hero = s.FindEntityByName("PlayerHero");
            assert(s.Registry().get<TagComponent>(hero).Group == "Player" && s.Registry().all_of<RigidBodyComponent>(hero));
            ++scenes;
        } else if (name.ends_with(".prefab.json")) {
            const auto e = PrefabSystem::InstantiatePrefab(s, f.path().string(), {1, 2, 3});
            assert(e != entt::null && s.Registry().all_of<MeshRendererComponent>(e));
            assert(Near(s.Registry().get<TransformComponent>(e).Position, {1, 2, 3}));
        }
    }
    assert(scenes == 2);
}

void TestPrefabRoundTrip() {
    Scene s;
    Populate(s);
    const auto src = s.FindEntityByName("Everything");
    const auto file = Temp("nested/dir/thing.prefab.json").string();
    std::lock_guard lock(s.Mutex()); // the Inspector saves while already holding the lock
    assert(PrefabSystem::SaveEntityAsPrefab(s, src, file));
    const auto copy = PrefabSystem::InstantiatePrefab(s, file, {9, 9, 9});
    assert(copy != entt::null);
    auto ja = EntityToJson(s.Registry(), src), jb = EntityToJson(s.Registry(), copy);
    assert(Near(s.Registry().get<TransformComponent>(copy).Position, {9, 9, 9}));
    ja["Transform"].erase("Position"); jb["Transform"].erase("Position");
    assert(ja == jb);
}

void TestSnapshot() {
    Scene s;
    const auto stay = s.CreateEntity("Stay"), gone = s.CreateEntity("Gone");
    s.Registry().get<TransformComponent>(stay).Position = {1, 1, 1};
    s.Registry().emplace<LightComponent>(gone);
    SceneSnapshot snap;
    snap.Capture(s);
    s.Registry().get<TransformComponent>(stay).Position = {5, 5, 5};
    s.Registry().emplace<NavAgentComponent>(stay);
    s.DestroyEntity(gone);
    s.CreateEntity("Spawned");
    snap.Restore(s);
    assert(Near(s.Registry().get<TransformComponent>(stay).Position, {1, 1, 1}));
    assert(!s.Registry().all_of<NavAgentComponent>(stay));
    assert(s.FindEntityByName("Spawned") == entt::null);
    assert(s.Registry().valid(gone) && s.FindEntityByName("Gone") == gone && s.Registry().all_of<LightComponent>(gone)); // same id
}

void TestPhysics() {
    Scene s;
    auto& r = s.Registry();
    auto add = [&](const char* n, glm::vec3 p, glm::vec3 half, RigidBodyComponent::BodyType t) {
        const auto e = s.CreateEntity(n);
        r.get<TransformComponent>(e).Position = p;
        auto& rb = r.emplace<RigidBodyComponent>(e);
        rb.BoxHalfExtents = half; rb.Type = t; rb.Restitution = 0.0f;
        return e;
    };
    add("Floor", {0, -0.5f, 0}, {20, 0.5f, 20}, RigidBodyComponent::BodyType::Static);
    const auto box = add("Box", {0, 3, 0}, {0.5f, 0.5f, 0.5f}, RigidBodyComponent::BodyType::Dynamic);
    const auto tilted = add("Tilted", {8, 1.5f, 0}, {0.5f, 0.5f, 0.5f}, RigidBodyComponent::BodyType::Kinematic);
    r.get<TransformComponent>(tilted).Rotation = {25, 40, 65};

    PhysicsWorld w;
    w.OnPlayStart(s);
    assert(w.GetBodyCount() == 3);
    for (int i = 0; i < 180; ++i) w.Step(s, kDt);
    assert(Near(r.get<TransformComponent>(box).Position.y, 0.5f, 0.03f)); // resting on the floor
    assert(Near(r.get<TransformComponent>(tilted).Rotation, {25, 40, 65}, 0.05f));

    // Moving an entity from code moves its body.
    r.get<TransformComponent>(box).Position = {3, 6, 0};
    w.Step(s, kDt);
    assert(r.get<TransformComponent>(box).Position.y > 5.9f && Near(r.get<TransformComponent>(box).Position.x, 3.0f, 0.01f));

    assert(w.SetLinearVelocity(s, box, {4, 0, 0}));
    w.Step(s, kDt);
    assert(Near(w.GetLinearVelocity(s, box).x, 4.0f, 0.1f));

    // Bodies follow entities that appear and disappear while playing.
    add("Late", {0, 5, 5}, {0.5f, 0.5f, 0.5f}, RigidBodyComponent::BodyType::Dynamic);
    s.DestroyEntity(box);
    w.Step(s, kDt);
    assert(w.GetBodyCount() == 3);
    w.OnPlayStop(s);
    assert(w.GetBodyCount() == 0 && !r.get<RigidBodyComponent>(tilted).Initialized);

    PhysicsWorld second; // two worlds can exist at once
    second.OnPlayStart(s);
    second.Step(s, kDt);
}

// The angle order used for drawing must be the one Jolt uses, or multi-axis rotations look wrong.
void TestRotationAgreesWithPhysics() {
    Scene s;
    auto& r = s.Registry();
    const auto e = s.CreateEntity("Spinner");
    const glm::vec3 euler{35, -50, 110};
    r.get<TransformComponent>(e).Rotation = euler;
    r.get<TransformComponent>(e).Position = {0, 50, 0};
    auto& rb = r.emplace<RigidBodyComponent>(e);
    rb.BoxHalfExtents = {0.5f, 1.0f, 2.0f};
    const glm::mat3 before(r.get<TransformComponent>(e).GetRotationMatrix());
    PhysicsWorld w;
    w.OnPlayStart(s);
    // A long thin box dropped on a corner turns; afterwards the matrix must still match the body.
    const auto floor = s.CreateEntity("Floor");
    r.get<TransformComponent>(floor).Position = {0, 46.5f, 0};
    auto& frb = r.emplace<RigidBodyComponent>(floor);
    frb.Type = RigidBodyComponent::BodyType::Static; frb.BoxHalfExtents = {20, 0.5f, 20};
    for (int i = 0; i < 600; ++i) w.Step(s, kDt);
    const glm::mat3 after(r.get<TransformComponent>(e).GetRotationMatrix());
    assert(glm::length(after[0] - before[0]) > 0.05f);
    // At rest a box lies on one of its faces: exactly one axis is vertical, and the height equals
    // that half extent. With mismatched angle orders the drawn box would sit at an odd tilt.
    const glm::vec3 half(0.5f, 1.0f, 2.0f);
    int vertical = -1;
    for (int i = 0; i < 3; ++i) if (std::fabs(after[i].y) > 0.999f) vertical = i;
    assert(vertical >= 0);
    assert(Near(r.get<TransformComponent>(e).Position.y - 47.0f, half[vertical], 0.03f));
}

void TestTerrainCollision() {
    Scene s;
    TerrainSystem t(32, 20.0f);
    t.Sculpt({0, 0, 0}, 6.0f, 3.0f);
    const auto e = s.CreateEntity("Ball");
    s.Registry().get<TransformComponent>(e).Position = {0, 8, 0};
    auto& rb = s.Registry().emplace<RigidBodyComponent>(e);
    rb.LockRotation = true; rb.Friction = 1.0f; rb.Restitution = 0.0f;
    PhysicsWorld w;
    w.OnPlayStart(s, &t);
    for (int i = 0; i < 90; ++i) w.Step(s, kDt);
    assert(s.Registry().get<TransformComponent>(e).Position.y > 2.8f); // stopped by the hill, not the plane below
}

void TestLua() {
    Scene s;
    std::vector<std::string> log;
    PlaySession play(s);
    play.Api().LogSink = [&](const std::string& m) { log.push_back(m); };
    play.Api().KeyDown = [](const std::string& k) { return k == "W"; };

    // Both OnUpdate signatures, OnStart once, private variables per entity.
    const char* counter = "local n = 0\nfunction OnStart(e) SetScale(e, 7, 7, 7) end\nfunction OnUpdate(e, dt) n = n + 1 SetPosition(e, n, dt, 0) end\n";
    const auto a = AddScripted(s, "A", "counter.lua", counter);
    const auto b = AddScripted(s, "B", "counter.lua", counter);
    const auto c = AddScripted(s, "C", "dtonly.lua", "local t = 0\nfunction OnUpdate(dt) t = t + dt; Transform.Position.y = t end\n");
    const auto d = AddScripted(s, "D", "perframe.lua", "COUNT = (COUNT or 0) + 1\nTransform.Position.x = COUNT\nif EntityName ~= 'D' then error('name') end\n");
    const auto k = AddScripted(s, "K", "keys.lua", "function OnUpdate(e, dt) if IsKeyDown('W') and not IsKeyDown('S') then SetLinearVelocity(e, 60, 0, 0) end end\n");
    AddScripted(s, "Bad", "bad.lua", "function OnUpdate(e, dt) local x = nil; x.y = 1 end\n");
    AddScripted(s, "Syntax", "syntax.lua", "function OnUpdate( oops\n");
    play.Start();
    for (int i = 0; i < 10; ++i) play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    auto pos = [&](entt::entity e) { return s.Registry().get<TransformComponent>(e).Position; };
    assert(Near(pos(a).x, 10) && Near(pos(b).x, 10) && Near(pos(a).y, kDt));
    assert(Near(s.Registry().get<TransformComponent>(a).Scale.x, 7));
    assert(Near(pos(c).y, 10 * kDt));
    assert(Near(pos(d).x, 10));
    assert(Near(pos(k).x, 10.0f, 0.01f)); // no body: moved directly at 60 m/s for ten frames
    assert(std::count_if(log.begin(), log.end(), [](const auto& l) { return l.find("[Lua Error]") == 0; }) == 2); // once each, not every frame

    // Spawning, lookups and destruction.
    assert(play.Scripts().ExecuteSnippet("local e = SpawnEntity('Made', 1, 2, 3); assert(FindEntityByName('Made') == e); assert(GetPosition(e).z == 3); SetPosition('Made', 4, 5, 6); DestroyEntity('C')"));
    assert(Near(pos(s.FindEntityByName("Made")), {4, 5, 6}));
    play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    assert(!s.Registry().valid(c));
    std::string err;
    assert(!play.Scripts().ExecuteSnippet("this is not lua", &err) && !err.empty());
    assert(!play.Scripts().ExecuteSnippet("dofile('x')"));

    // Facing: SetForward and GetForward agree.
    assert(play.Scripts().ExecuteSnippet("SetForward('Made', 3, 1, -2); local f = GetForward('Made'); local l = math.sqrt(14); assert(math.abs(f.x - 3/l) + math.abs(f.y - 1/l) + math.abs(f.z + 2/l) < 1e-4)", &err));

    // Hot reload.
    Write(Temp("counter.lua"), "function OnUpdate(e, dt) SetPosition(e, -5, 0, 0) end\n");
    fs::last_write_time(Temp("counter.lua"), fs::file_time_type::clock::now() + std::chrono::seconds(5));
    for (int i = 0; i < 40; ++i) play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    assert(Near(pos(a).x, -5));
    play.Stop();
}

void TestTriggers() {
    Scene s;
    PlaySession play(s);
    const auto target = AddScripted(s, "Target", "trigger.lua", "function OnTriggerEnter(e, other) if GetTag(other) == 'Projectile' then DestroyEntity(other) SetScale(e, 2, 2, 2) end end\n");
    auto& rb = s.Registry().emplace<RigidBodyComponent>(target);
    rb.Type = RigidBodyComponent::BodyType::Kinematic; rb.IsSensor = true;
    const auto bolt = s.CreateEntity("Bolt");
    s.Registry().get<TagComponent>(bolt).Group = "Projectile";
    s.Registry().get<TransformComponent>(bolt).Position = {-5, 0, 0};
    auto& brb = s.Registry().emplace<RigidBodyComponent>(bolt);
    brb.GravityFactor = 0; brb.IsSensor = true;
    play.Start();
    play.Physics().SetLinearVelocity(s, bolt, {20, 0, 0});
    for (int i = 0; i < 30; ++i) play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    assert(!s.Registry().valid(bolt));
    assert(Near(s.Registry().get<TransformComponent>(target).Scale.x, 2));
}

// Plays the bundled game with a scripted "player" and checks that it is actually playable.
void TestArenaGame() {
    Scene s;
    PlaySession play(s);
    std::vector<std::string> log;
    std::set<std::string> keys;
    play.Api().LogSink = [&](const std::string& m) { log.push_back(m); };
    play.Api().KeyDown = [&](const std::string& k) { return keys.contains(k); };
    assert(SceneSerializer(s).DeserializeFromJSON("Sandbox/ArenaWaveShooter/arena_wave_shooter.bge.json"));
    play.Start();
    auto run = [&](float seconds, const std::function<void()>& each = {}) {
        for (int i = 0; i < static_cast<int>(seconds * 60); ++i) { if (each) each(); play.Update(kDt, {0, 24, 20}, {0, -0.7f, -0.7f}); }
    };
    auto hero = [&] { return s.FindEntityByName("PlayerHero"); };
    auto pos = [&] { return s.Registry().get<TransformComponent>(hero()).Position; };

    keys = {"D"};
    run(1.0f);
    assert(Near(pos().x, 9.5f, 0.6f));
    assert(Near(pos().y, 0.9f, 0.05f)); // standing on the floor
    run(3.0f);
    assert(pos().x < 18.7f); // the wall stops the hero
    keys = {};

    // Aim at the nearest drone and hold fire until the first wave is cleared.
    int seen = 0;
    bool wave2 = false;
    for (int i = 0; i < 60 * 40 && !wave2; ++i) {
        const auto e = play.Api().FindByTag("Enemy");
        keys = {"Space"};
        if (e != entt::null) {
            ++seen;
            const glm::vec3 d = play.Api().Position(e) - pos();
            if (std::fabs(d.x) > 0.6f) keys.insert(d.x > 0 ? "D" : "A");
            else keys.insert(d.z > 0 ? "S" : "W");
        }
        play.Update(kDt, {0, 24, 20}, {0, -0.7f, -0.7f});
        for (const auto& l : log) wave2 = wave2 || l.find("Wave 2") != std::string::npos;
    }
    for (const auto& l : log) if (l.find("Error") != std::string::npos) { std::printf("%s\n", l.c_str()); assert(false); }
    assert(seen > 0 && wave2);

    // Doing nothing eventually loses, which reloads the arena.
    keys = {};
    bool restarted = false;
    for (int i = 0; i < 60 * 90 && !restarted; ++i) {
        play.Update(kDt, {0, 24, 20}, {0, -0.7f, -0.7f});
        for (const auto& l : log) restarted = restarted || l.find("restarting") != std::string::npos;
    }
    assert(restarted && hero() != entt::null && Near(pos().x, 0.0f, 0.1f));
    play.Stop();
}

void TestNavMesh() {
    Scene s;
    auto& r = s.Registry();
    const auto wall = s.CreateEntity("Wall");
    r.get<TransformComponent>(wall).Position = {0, 1, 0};
    auto& rb = r.emplace<RigidBodyComponent>(wall);
    rb.Type = RigidBodyComponent::BodyType::Static; rb.BoxHalfExtents = {0.5f, 1, 5};
    const auto agent = s.CreateEntity("Agent");
    r.get<TransformComponent>(agent).Position = {-4, 0.5f, 0};
    auto& nav = r.emplace<NavAgentComponent>(agent);
    nav.AutoPatrol = false; nav.Target = {4, 0.5f, 0}; nav.MoveSpeed = 4;
    NavMeshSystem mesh(64, 32.0f);
    mesh.BakeObstacles(s);
    bool crossed = false;
    for (int i = 0; i < 60 * 12; ++i) {
        mesh.UpdateAgents(s, kDt);
        const auto p = r.get<TransformComponent>(agent).Position;
        crossed = crossed || (std::fabs(p.x) < 0.5f && std::fabs(p.z) < 5.0f);
    }
    assert(!crossed && glm::length(r.get<TransformComponent>(agent).Position - glm::vec3(4, 0.5f, 0)) < 0.6f);
}

void TestSceneCommands() {
    Scene s;
    auto& r = s.Registry();
    auto count = [&](const std::string& part) { int n = 0; for (auto e : r.view<TagComponent>()) n += r.get<TagComponent>(e).Tag.find(part) != std::string::npos; return n; };
    assert(SceneCommands::Execute(s, "spawn 3 neon lights").Created == 3 && count("AI_NeonLight") == 3);
    assert(SceneCommands::Execute(s, "Build a red metal tower 8 high at 5, 0, -2 and add two enemies").Created == 10);
    const auto block = s.FindEntityByName("AI_TowerBlock_1");
    assert(Near(r.get<TransformComponent>(block).Position, {5, 0.5f, -2}) && r.get<MeshRendererComponent>(block).BaseColor.r > 0.8f && r.get<MeshRendererComponent>(block).Metallic > 0.9f);
    assert(SceneCommands::Execute(s, "12 blue spheres in a circle").Created == 12);
    assert(SceneCommands::Execute(s, "make the tower gold").Changed == 8 && Near(r.get<MeshRendererComponent>(block).BaseColor.g, 0.77f));
    assert(SceneCommands::Execute(s, "delete all lights").Removed == 3 && count("AI_NeonLight") == 0);
    assert(SceneCommands::Execute(s, "sunset").Changed == 1);
    const auto odd = SceneCommands::Execute(s, "please write me a sonnet");
    assert(!odd.Ok() && odd.Created == 0 && !odd.NotUnderstood.empty());
    assert(SceneCommands::Execute(s, "add 999999999999 cubes").Created == 200);
    for (const char* t : {"", " , ; and and", "at at at", "delete", "make the", "nan inf cubes at nan nan", "5 5 5 5"}) SceneCommands::Execute(s, t);
    SceneCommands::Execute(s, "clear everything");
    assert(r.view<TagComponent>().size() == 0);
}

void TestHttpApi() {
    Scene s;
    ScriptEngine scripts(s);
    AIBridgeServer server(s, scripts, 0);
    assert(server.Start());
    const int port = server.GetPort();
    auto post = [&](const std::string& path, const std::string& body, const std::string& type = "application/json", const std::map<std::string, std::string>& h = {}) { return Net::Post("127.0.0.1", port, path, body, type, 3000, h); };
    assert(post("/api/entity/spawn", R"({"name":"Remote","position":[1,2,3],"Light":{"Intensity":7}})").Ok());
    const auto e = s.FindEntityByName("Remote");
    assert(e != entt::null && Near(s.Registry().get<LightComponent>(e).Intensity, 7) && Near(s.Registry().get<TransformComponent>(e).Position.z, 3));
    assert(post("/api/ai/prompt", R"({"prompt":"add 2 cubes"})").Body.find("\"created\": 2") != std::string::npos);
    assert(post("/api/lua/exec", R"j({"code":"SetPosition('Remote', 8, 0, 0)"})j").Ok() && Near(s.Registry().get<TransformComponent>(e).Position.x, 8));
    assert(Net::Get("127.0.0.1", port, "/api/scene").Body.find("Remote") != std::string::npos);
    assert(post("/api/entity/spawn", "not json").Status == 400);
    assert(post("/api/ai/prompt", R"({"prompt":42})").Ok());
    // What a web page could send without permission is refused.
    assert(post("/api/lua/exec", R"({"code":"x=1"})", "text/plain").Status == 415);
    assert(post("/api/lua/exec", R"({"code":"x=1"})", "application/json", {{"Host", "evil.example:80"}}).Status == 403);

    // Requests from several threads while frames run.
    std::vector<std::thread> clients;
    for (int t = 0; t < 4; ++t) clients.emplace_back([&] { for (int i = 0; i < 25; ++i) post("/api/lua/exec", R"j({"code":"N = (N or 0) + 1; SpawnEntity('T', N, 0, 0)"})j"); });
    for (int i = 0; i < 200; ++i) { scripts.Update(kDt); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    for (auto& c : clients) c.join();
    assert(scripts.ExecuteSnippet("assert(N == 100)"));
}

void TestExport() {
    Scene s;
    TerrainSystem t;
    assert(SceneSerializer(s, &t).DeserializeFromJSON("Sandbox/ArenaWaveShooter/arena_wave_shooter.bge.json"));
    const auto loose = s.CreateEntity("Loose");
    Write(Temp("loose.bdb"), "x");
    s.Registry().emplace<MeshRendererComponent>(loose).AssetPath = Temp("loose.bdb").string();
    const fs::path out = Temp("Exported");
    fs::remove_all(out);
    const auto res = ExportStandaloneGame(s, &t, out, {});
    assert(res.Ok);
    for (const char* f : {"scene.bge.json", "Sandbox/ArenaWaveShooter/player_controller.lua", "Sandbox/ArenaWaveShooter/Prefabs/PlasmaBolt.prefab.json",
                          "Sandbox/ArenaWaveShooter/Audio/laser.wav", "Sandbox/GeneratedAssets/cyber_interceptor.bdb", "Assets/loose.bdb"}) assert(fs::exists(out / f));
    const auto cwd = fs::current_path();
    fs::current_path(out); // the package must work on its own
    Scene again;
    assert(SceneSerializer(again).DeserializeFromJSON("scene.bge.json"));
    assert(again.Registry().get<MeshRendererComponent>(again.FindEntityByName("Loose")).AssetPath == "Assets/loose.bdb");
    PlaySession play(again);
    std::vector<std::string> log;
    play.Api().LogSink = [&](const std::string& m) { log.push_back(m); };
    play.Start();
    for (int i = 0; i < 300; ++i) play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    assert(play.Api().CountWithTag("Enemy") > 0);
    for (const auto& l : log) assert(l.find("Error") == std::string::npos && l.find("Could not") == std::string::npos);
    play.Stop();
    fs::current_path(cwd);
}

void TestMeshAssets() {
    int n = 0;
    for (const auto& f : fs::recursive_directory_iterator("Sandbox")) {
        const auto ext = f.path().extension();
        if (ext != ".bdb" && ext != ".glb") continue;
        const auto m = LoadMeshAsset(f.path().string());
        assert(m.Valid && m.Normals.size() == m.Positions.size() && m.UVs.size() / 2 == m.Positions.size() / 3);
        for (auto i : m.Indices) assert(i < m.Positions.size() / 3);
        ++n;
    }
    assert(n >= 14);
    Write(Temp("junk.glb"), "glTF junk");
    Write(Temp("junk.bdb"), std::string("BDB1\x44\0\0\0\xff\xff\xff\x7f\xff\xff\xff\x7f", 16) + std::string(40, 'a'));
    assert(!LoadMeshAsset(Temp("junk.glb").string()).Valid && !LoadMeshAsset(Temp("junk.bdb").string()).Valid && !LoadMeshAsset("nope.gltf").Valid);

    // Two materials on two nodes, one of them moved: both must load, in the right place.
    Write(Temp("two.gltf"), R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],"nodes":[{"mesh":0},{"mesh":1,"translation":[10,0,0]}],
"meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]},{"primitives":[{"attributes":{"POSITION":0},"material":1}]}],
"materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]}},{"pbrMetallicRoughness":{"baseColorFactor":[0,0,1,1]}}],
"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],"bufferViews":[{"buffer":0,"byteLength":36}],
"buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}]})");
    const auto two = LoadMeshAsset(Temp("two.gltf").string());
    assert(two.Valid && two.SubMeshes.size() == 2 && two.Positions.size() == 18 && Near(two.Positions[9], 10.0f) && Near(two.SubMeshes[1].BaseColorFactor.b, 1.0f));
    assert(Near(two.Normals[2], 1.0f)); // normals generated when the file has none

    auto crystal = LoadMeshAsset("Sandbox/Crystals/nacl_rocksalt.bdb");
    crystal.BaseColorFactor = {0.2f, 0.4f, 0.6f, 1.0f};
    assert(SaveMeshAsGLB(crystal, Temp("out.glb").string()));
    const auto back = LoadMeshAsset(Temp("out.glb").string());
    assert(back.Valid && back.Positions == crystal.Positions && back.Indices == crystal.Indices && Near(back.BaseColorFactor.g, 0.4f));
}

void TestCSharp() {
    const fs::path dll = "Sandbox/ArenaWaveShooter/Scripts/CSharp/ArenaWaveShooter.dll";
    if (!fs::exists(dll)) { std::printf("  (skipped: build %s with dotnet to test C#)\n", dll.string().c_str()); return; }
    Scene s;
    PlaySession play(s);
    std::vector<std::string> log;
    std::set<std::string> keys;
    play.Api().LogSink = [&](const std::string& m) { log.push_back(m); };
    play.Api().KeyDown = [&](const std::string& k) { return keys.contains(k); };
    assert(SceneSerializer(s).DeserializeFromJSON("Sandbox/ArenaWaveShooter/ArenaWaveShooter.bge.json"));
    play.Start();
    keys = {"D", "Space"};
    for (int i = 0; i < 60; ++i) play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    if (!play.CSharp().IsRuntimeReady()) std::printf("%s\n", play.CSharp().GetStatus().c_str());
    assert(play.CSharp().IsRuntimeReady());
    assert(Near(play.Api().Position(s.FindEntityByName("PlayerHero")).x, 9.5f, 0.6f)); // moved by C#
    assert(play.Api().CountWithTag("Projectile") > 0);
    // Drones appear at random spots, so one can be shot or rammed before the loop ends.
    bool spawned = false; // by the C# wave director
    for (int i = 0; i < 120; ++i) {
        play.Update(kDt, {0, 0, 0}, {0, 0, -1});
        spawned = spawned || play.Api().CountWithTag("Enemy") > 0;
    }
    assert(spawned);
    play.CSharp().InvokeStatic("ArenaWaveShooter.WaveDirector", "RegisterKill", 100);
    auto logged = [&](const char* t) { return std::any_of(log.begin(), log.end(), [&](const auto& l) { return l.find(t) != std::string::npos; }); };
    assert(logged("Arena Wave 1 started") && logged("Score: 100") && !logged("Error") && !logged("threw"));
    play.Stop();
    play.Start(); // a second run starts clean
    play.Update(kDt, {0, 0, 0}, {0, 0, -1});
    play.Stop();
}

} // namespace

// engine_test [name] runs only the tests whose name contains the text.
int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    const std::pair<const char*, void (*)()> tests[] = {
        {"Scene round trip", TestSceneRoundTrip}, {"Bad files", TestBadFiles}, {"Sandbox scenes", TestSandboxScenesLoad},
        {"Prefab round trip", TestPrefabRoundTrip}, {"Play/Stop snapshot", TestSnapshot}, {"Physics", TestPhysics},
        {"Rotation order", TestRotationAgreesWithPhysics}, {"Terrain collision", TestTerrainCollision}, {"Lua", TestLua},
        {"Triggers", TestTriggers}, {"Nav mesh", TestNavMesh}, {"Scene commands", TestSceneCommands}, {"HTTP API", TestHttpApi},
        {"Mesh assets", TestMeshAssets}, {"Export", TestExport}, {"Arena game", TestArenaGame}, {"C#", TestCSharp}};
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    for (const auto& [name, fn] : tests) {
        if (std::string(name).find(only) == std::string::npos) continue;
        std::printf("[ RUN  ] %s\n", name);
        fn();
        std::printf("[ PASS ] %s\n", name);
    }
    fs::remove_all(fs::temp_directory_path() / "bge_engine_test");
    return 0;
}
