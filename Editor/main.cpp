#include <string_view>
#include <unordered_map>
#include "../Engine/Cinema/SpatialAudioBridge.hpp"
#include "Panels/GenerativeGamingPanel.hpp"
#include "Engine/AI/GenerativeGamingBridge.hpp"
#include "../Engine/Cinema/ViewportFrameStreamer.hpp"
#include "../Engine/AI/CinemaNpcEcsSystem.hpp"
#include "Panels/GenerativeCinemaPanel.hpp"
#include "Editor/Panels/ProfilerPanel.hpp"
#include "Editor/Panels/FurnishingsPanel.hpp"
#ifdef BGE_HAS_FURNITURE_STUDIO
#include "Editor/Tools/FurnitureStudioHost.hpp"
#endif
#include "Engine/Audio/SpatialAudioEngine.hpp"
#include <chrono>
#include "../Engine/Editor/ViewportOverlays.hpp"
#include "../Engine/Editor/AssetGenIntegration.hpp"
#include "imgui.h"
#include "imgui_internal.h" // DockBuilder
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "ImGuizmo.h"
#include <GLFW/glfw3.h>
#include <glm/gtc/type_ptr.hpp>
#include <vector>
#include <cstdio>
#include <filesystem>
namespace fs = std::filesystem;

#include "ECS/Scene.hpp"
#include "ECS/Components.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/PrefabSystem.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "generative_bridge/BdbPbrBridge.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/CSharpHost.hpp"
#include "Scripting/AIBridgeServer.hpp"
#include "Renderer/ViewportRenderer.hpp"
#include "Physics/PhysicsWorld.hpp"
#include "Audio/AudioEngine.hpp"
#include "World/TerrainSystem.hpp"
#include "FX/ParticleSystem.hpp"
#include "AI/NavMeshSystem.hpp"
#include <httplib.h>
#include "generative_bridge/BriansEngineNarrativeBridge.hpp"
#include "generative_bridge/BriansCinemaAssetLoader.hpp"
#include "generative_bridge/DdgSceneRuntime.hpp"

static void BuildDefaultLayout(ImGuiID dockspace) {
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, ImGui::GetMainViewport()->WorkSize);
    ImGuiID center = dockspace, left = 0, right = 0, bottom = 0, leftLower = 0;
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.17f, &left, &center);
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, &right, &center);
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.27f, &bottom, &center);
    ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.45f, &leftLower, &left);
    ImGui::DockBuilderDockWindow("3D Viewport", center);
    ImGui::DockBuilderDockWindow("Scene Hierarchy", left);
    for (const char* name : {"BriansFurnishings CAD", "Terrain & Post-FX"}) ImGui::DockBuilderDockWindow(name, leftLower);
    for (const char* name : {"Inspector", "Generative Cinema", "GenerativeGaming Telemetry", "AI 3D Asset Generator"}) ImGui::DockBuilderDockWindow(name, right);
    for (const char* name : {"Asset Browser", "Console", "AI Scene Generator", "Profiler & Frame Debugger", "Profiler & Audio Debugger"}) ImGui::DockBuilderDockWindow(name, bottom);
    ImGui::DockBuilderFinish(dockspace);
}

// BriansGameEditor --furniture [design.bfd.json] opens straight into the Furniture Studio.
int main(int argc, char** argv) {
    BriansEngine::AI::GenerativeGamingBridge::Get().Start("http://127.0.0");
    BriansEngine::Editor::GenerativeGamingPanel generativeGamingPanel;


    bge::cinema::CinemaLiveSync g_cinema_sync("127.0.0.1", 8080, 500);
    bge::ai::CinemaNpcController g_cinema_protag_ai;
    bge::ai::CinemaNpcController g_cinema_antag_ai;
    g_cinema_sync.RegisterNpcController("protagonist", &g_cinema_protag_ai);
    g_cinema_sync.RegisterNpcController("antagonist", &g_cinema_antag_ai);
    g_cinema_sync.Start();
    bge::cinema::ViewportFrameStreamer g_viewport_streamer("127.0.0.1", 8080, 12);
    g_viewport_streamer.Start();
    bge::cinema::SpatialAudioBridge g_spatial_bridge("127.0.0.1", 8080, 10);
    g_spatial_bridge.Start();
    bge::cinema::CinemaDirectorCamera g_director_cam;
    bge::editor::GenerativeCinemaPanel g_cinema_panel(&g_cinema_sync, &g_director_cam);

    BGE::SpatialAudioEngine::Get().Initialize();
    static BGE::ProfilerPanel s_ProfilerPanel;
    static BGE::FurnishingsPanel s_FurnishingsPanel;
    static auto s_LastFrameTime = std::chrono::high_resolution_clock::now();
    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    GLFWwindow* window = glfwCreateWindow(1600, 960, "BriansGameEngine IDE (AGPL-3.0)", nullptr, nullptr);
    if (!window) { BGE::SpatialAudioEngine::Get().Shutdown();
    glfwTerminate(); return -1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    BGE::Scene activeScene("MainLevel");
    BGE::ScriptEngine scriptEngine(activeScene);
    BGE::CSharpHost csharpHost(activeScene);
    BGE::AIBridgeServer aiBridge(activeScene, scriptEngine, 8090);
    BGE::ViewportRenderer viewportRenderer;
    BGE::PhysicsWorld physicsWorld;
    BGE::AudioEngine audioEngine;
    BGE::TerrainSystem terrainSystem(64, 40.0f);
    BGE::ParticleSystem particleSystem;
    BGE::NavMeshSystem navMeshSystem(32, 32.0f);
    float fpsHistory[90] = {0}; int fpsOffset = 0;
    char aiPromptBuf[512] = "spawn 3 neon lights";
    float brushRadius = 3.5f, brushStrength = 0.25f;
    bool sculptMode = false;
    bool showSkeletonGizmo = true;
    bool clickToMoveMode = true;
    aiBridge.Start();

    auto floorEnt = activeScene.CreateEntity("Ground_Floor");
    auto& floorTc = activeScene.Registry().get<BGE::TransformComponent>(floorEnt);
    floorTc.Position = {0.0f, -0.504f, 0.0f}; floorTc.Scale = {12.0f, 1.0f, 12.0f};
    auto& floorMc = activeScene.Registry().emplace<BGE::MeshRendererComponent>(floorEnt);
    floorMc.BaseColor = {0.28f, 0.30f, 0.34f, 1.0f};
    auto& floorRb = activeScene.Registry().emplace<BGE::RigidBodyComponent>(floorEnt);
    floorRb.Type = BGE::RigidBodyComponent::BodyType::Static; floorRb.BoxHalfExtents = {6.0f, 0.5f, 6.0f};

    auto player = activeScene.CreateEntity("Player_Cube");
    activeScene.Registry().get<BGE::TransformComponent>(player).Position = {0.0f, 4.0f, 0.0f};
    activeScene.Registry().emplace<BGE::MeshRendererComponent>(player);
    activeScene.Registry().emplace<BGE::RigidBodyComponent>(player);
    auto ptLight = activeScene.CreateEntity("Warm_PointLight");
    activeScene.Registry().get<BGE::TransformComponent>(ptLight).Position = {2.2f, 2.5f, 2.0f};
    activeScene.Registry().emplace<BGE::LightComponent>(ptLight);

    auto campfire = activeScene.CreateEntity("Campfire_Emitter");
    activeScene.Registry().get<BGE::TransformComponent>(campfire).Position = {-2.5f, 0.2f, 1.5f};
    activeScene.Registry().emplace<BGE::ParticleEmitterComponent>(campfire);

    auto npc = activeScene.CreateEntity("Patrol_NPC");
    activeScene.Registry().get<BGE::TransformComponent>(npc).Position = {4.0f, 0.5f, 4.0f};
    auto& npcMc = activeScene.Registry().emplace<BGE::MeshRendererComponent>(npc);
    npcMc.BaseColor = {0.2f, 0.85f, 0.45f, 1.0f};
    activeScene.Registry().emplace<BGE::NavAgentComponent>(npc);

    entt::entity selectedEntity = player;
    fs::path assetDir = fs::current_path();
    ImGuizmo::OPERATION gizmoOp = ImGuizmo::TRANSLATE;
    bool isPlaying = false;
#ifdef BGE_HAS_FURNITURE_STUDIO
    BGE::FurnitureStudioHost furnitureStudio(activeScene, viewportRenderer, s_FurnishingsPanel, selectedEntity);
    s_FurnishingsPanel.OpenStudio = [&] { furnitureStudio.Open(); };
    if (argc > 1 && std::string_view(argv[1]) == "--furniture") furnitureStudio.Open(argc > 2 ? argv[2] : "");
#else
    (void)argc; (void)argv;
#endif
    std::vector<std::string> consoleLogs = {
        "[BGE] Engine Initialized (C++20 / EnTT / PBR Shadows / Skybox / Jolt / Lua + C#)",
        "[C#] " + csharpHost.GetStatus(),
        "[Controls] W/E/R = Gizmos | RMB + WASD = Fly Camera"
    };

    static bool showHierarchy = true;
    static bool showInspector = true;
    static bool showViewport = true;
    static bool showAssetBrowser = true;
    static bool showAiGenerator = true;
    static bool showTerrainPostFx = true;
    static bool showProfiler = true;
    static bool showConsole = true;
    static const char* focusWindowName = nullptr;

    double lastTime = glfwGetTime();

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        bge::ai::CinemaNpcEcsSystem::Update(activeScene, g_cinema_protag_ai, g_cinema_antag_ai, 0.016f);
        if (g_cinema_sync.HasAsset()) {
            auto live_asset = g_cinema_sync.GetLatestAsset();
            bge::ai::CinemaNpcEcsSystem::ApplyWorldConstraints(activeScene, live_asset.narrative_matrix.propagated_constraints, 0.016f);
            bge::ai::CinemaNpcEcsSystem::EnforceBigArchTrajectories(activeScene, live_asset, 0.016f);
            g_director_cam.Update(activeScene, live_asset, 0.016f);
            bge::ai::CinemaNpcEcsSystem::ApplyRemoteGccInput(activeScene, g_cinema_sync.GetLatestGccInput(), g_director_cam.GetFocalTargetRole());
        }
#ifdef BGE_HAS_FURNITURE_STUDIO
        // The Studio takes over the whole window, so the game view rests meanwhile.
        if (furnitureStudio.IsOpen()) {
            lastTime = glfwGetTime();
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            furnitureStudio.Draw();
            ImGui::Render();
            int studioW, studioH;
            glfwGetFramebufferSize(window, &studioW, &studioH);
            glViewport(0, 0, studioW, studioH);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glfwSwapBuffers(window);
            continue;
        }
#endif
        double now = glfwGetTime();
        float dt = static_cast<float>(now - lastTime);
        lastTime = now;

        if (isPlaying) {
            scriptEngine.Update(dt);
            csharpHost.Update(dt);
            physicsWorld.Step(activeScene, dt);
            navMeshSystem.UpdateAgents(activeScene, dt);
            audioEngine.Update(activeScene, viewportRenderer.GetCameraPosition(), viewportRenderer.GetCameraForward());
        }

        // Scenes loaded from disk name their meshes; hand those to the GPU once.
        for (auto e : activeScene.Registry().view<BGE::MeshRendererComponent>()) {
            auto& mc = activeScene.Registry().get<BGE::MeshRendererComponent>(e);
            if (!mc.Loaded || mc.AssetPath.empty() || viewportRenderer.HasMeshForEntity(static_cast<uint32_t>(e))) continue;
            auto mesh = BGE::GLBAssetLoader::LoadGLTFOrGLB(mc.AssetPath);
            mc.Loaded = mesh.Valid;
            viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(e), mesh);
        }
        particleSystem.Update(activeScene, dt);
        viewportRenderer.Render(activeScene, dt, isPlaying, &terrainSystem, &particleSystem);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();
        const ImGuiID dockspace = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
        // First run, or a layout that was never arranged: give every panel a home.
        static int layoutFrame = 0;
        static bool layoutBuilt = false;
        if (layoutBuilt && layoutFrame == 10)
            for (const char* name : {"Asset Browser", "BriansFurnishings CAD", "Inspector", "3D Viewport"}) {
                ImGui::SetWindowFocus(name);
                if (ImGuiWindow* w = ImGui::FindWindowByName(name); w && w->DockNode && w->DockNode->TabBar)
                    w->DockNode->TabBar->NextSelectedTabId = w->TabId;
            }
        if (++layoutFrame == 1) {
            ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
            if (!node || (!node->IsSplitNode() && node->Windows.Size == 0 && !fs::exists("imgui.ini"))) { BuildDefaultLayout(dockspace); layoutBuilt = true; }
        }

        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("Save Scene (scene.bge.json)")) {
                    BGE::SceneSerializer s(activeScene);
                    if (s.SerializeToJSON("scene.bge.json")) consoleLogs.push_back("[Serializer] Saved scene.bge.json");
                }
                if (ImGui::MenuItem("Load Scene (scene.bge.json)")) {
                    BGE::SceneSerializer s(activeScene);
                    if (s.DeserializeFromJSON("scene.bge.json")) consoleLogs.push_back("[Serializer] Loaded scene.bge.json");
                }
                if (ImGui::MenuItem("Load Group 12 Crystals (ZnCl2, CdI2, HgCl2)")) {
                    struct CrystalSpec { const char* name; const char* path; float x; glm::vec4 col; };
                    CrystalSpec specs[3] = {
                        {"ZnCl2_Network", "Sandbox/Crystals/zncl2_network.bdb", -1.4f, {0.30f, 0.85f, 1.00f, 1.0f}},
                        {"CdI2_Layers",   "Sandbox/Crystals/cdi2_layers.bdb",    0.0f, {1.00f, 0.78f, 0.25f, 1.0f}},
                        {"HgCl2_Crystal", "Sandbox/Crystals/hgcl2_crystal.bdb",  1.4f, {0.95f, 0.35f, 0.55f, 1.0f}}
                    };
                    for (const auto& sp : specs) {
                        std::string resolved = fs::exists(sp.path) ? sp.path : (std::string("../") + sp.path);
                        if (!fs::exists(resolved)) {
                            consoleLogs.push_back(std::string("[Crystals Error] Missing file: ") + sp.path);
                        } else {
                            auto ce = activeScene.CreateEntity(sp.name);
                            auto& ctc = activeScene.Registry().get<BGE::TransformComponent>(ce);
                            ctc.Position = {sp.x, 3.2f + std::abs(sp.x) * 0.7f, 0.0f};
                            ctc.Rotation = {15.0f * sp.x, 25.0f, -12.0f * sp.x};
                            auto& cmc = activeScene.Registry().emplace<BGE::MeshRendererComponent>(ce);
                            cmc.AssetPath = resolved;
                            auto cmesh = brians_engine::ddg::LoadBdbAsPbrMesh(resolved);
                            if (cmesh.Valid) {
                                cmc.Loaded = true; cmc.BaseColor = cmesh.BaseColorFactor;
                                cmc.HasAlbedoTex = cmesh.AlbedoTexture.Valid;
                                cmc.Metallic = cmesh.MetallicFactor; cmc.Roughness = cmesh.RoughnessFactor;
                                viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(ce), cmesh);
                            }
                            auto& crb = activeScene.Registry().emplace<BGE::RigidBodyComponent>(ce);
                            crb.Type = BGE::RigidBodyComponent::BodyType::Dynamic;
                            crb.BoxHalfExtents = {1.1f, 1.1f, 1.1f};
                            selectedEntity = ce;
                        }
                    }
                    consoleLogs.push_back("[Crystals] Spawned ZnCl2, CdI2, and HgCl2 crystal manifolds!");
                }
                if (ImGui::MenuItem("Load Classic Crystal Unit Cells (NaCl, Diamond, Ice Ih, Perovskite)")) {
                    struct ClassicSpec { const char* name; const char* path; float x; };
                    ClassicSpec specs[] = {
                        {"NaCl_RockSalt",     "Sandbox/Crystals/nacl_rocksalt.bdb",     -4.8f},
                        {"Diamond_Cubic",     "Sandbox/Crystals/diamond_cubic.bdb",     -1.6f},
                        {"Ice_Ih_Hexagonal",  "Sandbox/Crystals/ice_ih_hexagonal.bdb",   1.6f},
                        {"Perovskite_CaTiO3", "Sandbox/Crystals/perovskite_catio3.bdb",  4.8f}
                    };
                    for (const auto& sp : specs) {
                        std::string resolved = fs::exists(sp.path) ? sp.path : (std::string("../") + sp.path);
                        if (!fs::exists(resolved)) {
                            consoleLogs.push_back(std::string("[Crystals Error] Missing file: ") + sp.path);
                        } else {
                            auto ce = activeScene.CreateEntity(sp.name);
                            auto& ctc = activeScene.Registry().get<BGE::TransformComponent>(ce);
                            ctc.Position = {sp.x, 3.2f + std::abs(sp.x) * 0.7f, 0.0f};
                            ctc.Rotation = {15.0f * sp.x, 25.0f, -12.0f * sp.x};
                            auto& cmc = activeScene.Registry().emplace<BGE::MeshRendererComponent>(ce);
                            cmc.AssetPath = resolved;
                            auto cmesh = brians_engine::ddg::LoadBdbAsPbrMesh(resolved);
                            if (cmesh.Valid) {
                                cmc.Loaded = true; cmc.BaseColor = cmesh.BaseColorFactor;
                                cmc.HasAlbedoTex = cmesh.AlbedoTexture.Valid;
                                cmc.Metallic = cmesh.MetallicFactor; cmc.Roughness = cmesh.RoughnessFactor;
                                viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(ce), cmesh);
                            }
                            auto& crb = activeScene.Registry().emplace<BGE::RigidBodyComponent>(ce);
                            crb.Type = BGE::RigidBodyComponent::BodyType::Dynamic;
                            crb.BoxHalfExtents = {1.1f, 1.1f, 1.1f};
                            selectedEntity = ce;
                        }
                    }
                    consoleLogs.push_back("[Crystals] Spawned NaCl, Diamond, Ice Ih, and Perovskite!");
                }
                if (ImGui::MenuItem("Load Sci-Fi Fractal Orbit Showcase")) {
                    const std::string luaPath = "Sandbox/FractalCosmos/fractal_orbit.lua";
                    auto spawnNode = [&](const std::string& n, glm::vec3 pos, glm::vec3 scl, glm::vec4 col, float met) {
                        auto e = activeScene.CreateEntity(n);
                        auto& tc = activeScene.Registry().get<BGE::TransformComponent>(e);
                        tc.Position = pos; tc.Scale = scl;
                        auto& mc = activeScene.Registry().emplace<BGE::MeshRendererComponent>(e);
                        mc.BaseColor = col; mc.Metallic = met; mc.Roughness = 0.2f;
                        if (fs::exists(luaPath)) {
                            auto& sc = activeScene.Registry().emplace<BGE::ScriptComponent>(e);
                            sc.ScriptPath = luaPath; sc.Active = true;
                        }
                        return e;
                    };
                    selectedEntity = spawnNode("FractalCore_Star", {0.0f, 2.6f, 0.0f}, {1.2f, 1.2f, 1.2f}, {1.0f, 0.78f, 0.22f, 1.0f}, 0.8f);
                    for (int i = 1; i <= 4; ++i) {
                        spawnNode("FractalRing_" + std::to_string(i), {3.2f, 2.6f, 0.0f}, {0.48f, 0.48f, 0.48f}, {0.25f, 0.82f, 1.0f, 1.0f}, 0.5f);
                        for (int j = 1; j <= 2; ++j) {
                            spawnNode("FractalSub_" + std::to_string(i) + "_" + std::to_string(j), {4.0f, 2.6f, 0.0f}, {0.20f, 0.20f, 0.20f}, {0.95f, 0.42f, 0.88f, 1.0f}, 0.3f);
                        }
                    }
                    consoleLogs.push_back("[FractalCosmos] Spawned 13-body nested fractal orbit showcase!");
                }
                if (ImGui::MenuItem("Load Arena Wave Shooter Template")) {
                    BGE::SceneSerializer s(activeScene);
                    if (s.DeserializeFromJSON("Sandbox/ArenaWaveShooter/arena_wave_shooter.bge.json")) {
                        BGE::PrefabSystem::InstantiatePrefab(activeScene, "Sandbox/ArenaWaveShooter/Prefabs/PlasmaBeacon.prefab.json", {-3.5f, 0.9f, -3.5f});
                        BGE::PrefabSystem::InstantiatePrefab(activeScene, "Sandbox/ArenaWaveShooter/Prefabs/EnemyDrone.prefab.json", {4.5f, 0.5f, -4.0f});
                        consoleLogs.push_back("[StarterTemplate] Loaded Arena Wave Shooter + Prefabs!");
                    }
                }
                if (ImGui::MenuItem("Export WebAssembly / WebGL2 Build (WebBuild/)")) {
                    fs::create_directories("WebBuild");
                    BGE::SceneSerializer s(activeScene);
                    s.SerializeToJSON("WebBuild/scene.bge.json");
                    fs::copy_file("Web/shell.html", "WebBuild/index.html", fs::copy_options::overwrite_existing);
                    int rc = std::system("bash Web/build_web.sh");
                    consoleLogs.push_back(rc == 0 ? "[WebExport] Compiled WebBuild/index.html + .wasm!" : "[WebExport] Packaged WebBuild/ (install emcc via brew install emscripten to compile .wasm)");
                }
                if (ImGui::MenuItem("Export Standalone Build (ExportedGame/)")) {
                    fs::create_directories("ExportedGame");
                    BGE::SceneSerializer s(activeScene);
                    s.SerializeToJSON("ExportedGame/scene.bge.json");
                    if (fs::exists("build/BriansGamePlayer")) {
                        fs::copy_file("build/BriansGamePlayer", "ExportedGame/BriansGamePlayer", fs::copy_options::overwrite_existing);
                        consoleLogs.push_back("[Exporter] Exported standalone game to ExportedGame/BriansGamePlayer");
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("GameObject")) {
                if (ImGui::MenuItem("Create Cube Entity")) {
                    selectedEntity = activeScene.CreateEntity("Cube_Object");
                    activeScene.Registry().get<BGE::TransformComponent>(selectedEntity).Position = {0.0f, 3.0f, 0.0f};
                    activeScene.Registry().emplace<BGE::MeshRendererComponent>(selectedEntity);
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Window")) {
                auto toggleItem = [](const char* label, bool& flag) {
                    if (ImGui::MenuItem(label, nullptr, &flag)) {
                        if (flag) focusWindowName = label;
                    }
                };
                toggleItem("Scene Hierarchy", showHierarchy);
                toggleItem("Inspector", showInspector);
                toggleItem("3D Viewport", showViewport);
                toggleItem("Asset Browser", showAssetBrowser);
                toggleItem("AI Scene Generator", showAiGenerator);
                toggleItem("Terrain & Post-FX", showTerrainPostFx);
                toggleItem("Profiler & Frame Debugger", showProfiler);
                toggleItem("Console", showConsole);
                ImGui::MenuItem("Room Planner", nullptr, &s_FurnishingsPanel.Visible);
                ImGui::Separator();
                if (ImGui::MenuItem("Show All Windows")) {
                    showHierarchy = showInspector = showViewport = showAssetBrowser = true;
                    showAiGenerator = showTerrainPostFx = showProfiler = showConsole = true;
                }
                if (ImGui::MenuItem("Focus Scene Hierarchy")) {
                    showHierarchy = true;
                    focusWindowName = "Scene Hierarchy";
                }
                if (ImGui::MenuItem("Focus Inspector")) {
                    showInspector = true;
                    focusWindowName = "Inspector";
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
#ifdef BGE_HAS_FURNITURE_STUDIO
            if (ImGui::Button("Furniture Studio")) furnitureStudio.Open();
            ImGui::Separator();
#endif
            if (ImGui::RadioButton("Move (W)", gizmoOp == ImGuizmo::TRANSLATE)) gizmoOp = ImGuizmo::TRANSLATE;
            if (ImGui::RadioButton("Rotate (E)", gizmoOp == ImGuizmo::ROTATE)) gizmoOp = ImGuizmo::ROTATE;
            if (ImGui::RadioButton("Scale (R)", gizmoOp == ImGuizmo::SCALE)) gizmoOp = ImGuizmo::SCALE;
            ImGui::Separator();
            if (ImGui::Button(isPlaying ? "Stop" : "Play")) {
                isPlaying = !isPlaying;
                if (isPlaying) { physicsWorld.OnPlayStart(activeScene); audioEngine.OnPlayStart(activeScene); }
                else { physicsWorld.OnPlayStop(activeScene); audioEngine.OnPlayStop(activeScene); }
            }
            ImGui::EndMainMenuBar();
        }

        if (showHierarchy) {
            if (focusWindowName && std::string_view(focusWindowName) == "Scene Hierarchy") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Scene Hierarchy", &showHierarchy)) {
        {
            std::lock_guard<std::mutex> lock(activeScene.Mutex());
            auto view = activeScene.Registry().view<BGE::TagComponent>();
            for (auto entity : view) {
                const auto& tag = view.get<BGE::TagComponent>(entity).Tag;
                if (ImGui::Selectable(tag.c_str(), selectedEntity == entity)) selectedEntity = entity;
            }
        }
            }
            ImGui::End();
        }

        if (showInspector) {
            if (focusWindowName && std::string_view(focusWindowName) == "Inspector") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Inspector", &showInspector)) {
        {
            std::lock_guard<std::mutex> lock(activeScene.Mutex());
            auto& reg = activeScene.Registry();
            if (selectedEntity != entt::null && reg.valid(selectedEntity)) {
                auto& tag = reg.get<BGE::TagComponent>(selectedEntity).Tag;
                char buf[256]; snprintf(buf, sizeof(buf), "%s", tag.c_str());
                if (ImGui::InputText("Name", buf, sizeof(buf))) tag = buf;

                if (ImGui::Button("Save Entity as .prefab.json")) {
                    std::string pName = "Sandbox/ArenaWaveShooter/Prefabs/" + tag + ".prefab.json";
                    if (BGE::PrefabSystem::SaveEntityAsPrefab(activeScene, selectedEntity, pName))
                        consoleLogs.push_back("[Prefab] Saved " + pName);
                }
                ImGui::Separator();

                if (reg.all_of<BGE::TransformComponent>(selectedEntity)) {
                    auto& tc = reg.get<BGE::TransformComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
                        ImGui::DragFloat3("Position", &tc.Position.x, 0.1f);
                        ImGui::DragFloat3("Rotation", &tc.Rotation.x, 0.5f);
                        ImGui::DragFloat3("Scale", &tc.Scale.x, 0.05f);
                    }
                }

                if (reg.all_of<BGE::MeshRendererComponent>(selectedEntity)) {
                    auto& mc = reg.get<BGE::MeshRendererComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("PBR Mesh Renderer", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char pathBuf[512]; snprintf(pathBuf, sizeof(pathBuf), "%s", mc.AssetPath.c_str());
                        if (ImGui::InputText("GLB/glTF Path", pathBuf, sizeof(pathBuf))) mc.AssetPath = pathBuf;
                        if (ImGui::Button("Load PBR Mesh")) {
                            auto mesh = mc.AssetPath.ends_with(".bdb") ? brians_engine::ddg::LoadBdbAsPbrMesh(mc.AssetPath) : BGE::GLBAssetLoader::LoadGLTFOrGLB(mc.AssetPath);
                            mc.Loaded = mesh.Valid; mc.BaseColor = mesh.BaseColorFactor;
                            mc.Metallic = mesh.MetallicFactor; mc.Roughness = mesh.RoughnessFactor;
                            mc.HasAlbedoTex = mesh.AlbedoTexture.Valid; mc.HasNormalTex = mesh.NormalTexture.Valid; mc.HasSkin = mesh.Skeleton.HasSkin;
                            if (mc.HasSkin) activeScene.Registry().get_or_emplace<BGE::AnimatorComponent>(selectedEntity);
                            if (mesh.Valid) viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(selectedEntity), mesh);
                            consoleLogs.push_back(mesh.Valid ? "[PBR] Loaded GLB + Embedded Textures" : "[PBR] Failed to load GLB");
                        }
                        ImGui::ColorEdit4("Base Color", &mc.BaseColor.r);
                        ImGui::SliderFloat("Metallic", &mc.Metallic, 0.0f, 1.0f);
                        ImGui::SliderFloat("Roughness", &mc.Roughness, 0.05f, 1.0f);

                        if (mc.AssetPath.ends_with(".bdb")) {
                            static std::unordered_map<std::string, brians_engine::ddg::CrystalInspectorMetrics> s_CrystalCache;
                            auto& cm = s_CrystalCache[mc.AssetPath];
                            if (!cm.valid && fs::exists(mc.AssetPath)) {
                                cm = brians_engine::ddg::AnalyzeBdbCrystallography(mc.AssetPath);
                            }
                            if (cm.valid && ImGui::CollapsingHeader("Crystallography & DEC Readout", ImGuiTreeNodeFlags_DefaultOpen)) {
                                ImGui::TextColored(ImVec4(0.40f, 0.90f, 1.00f, 1.0f), "Species: %s", cm.formula.c_str());
                                ImGui::TextWrapped("Lattice: %s", cm.topology.c_str());
                                ImGui::TextWrapped("Stoichiometry (BDB1 Z-Tags): %s", cm.composition.c_str());
                                ImGui::Separator();
                                ImGui::Text("Topology: %u Verts | %u Faces | %u Cotan Edges", cm.vertex_count, cm.face_count, cm.cotan_edge_count);
                                ImGui::Text("Bond/Edge Length (min / mean / max): %.3f / %.3f / %.3f A", cm.min_edge_len, cm.mean_edge_len, cm.max_edge_len);
                                ImGui::Text("Mean Facet Angle: %.2f deg", cm.mean_angle_deg);
                                ImGui::Text("DEC Mean Curvature (H_avg): %.4f", cm.avg_mean_curvature);
                                ImGui::Text("WoS Inscribed Radius: %.4f | Ray Diff: %.4f", cm.wos_center_radius, cm.ray_diff_spread);
                                ImGui::Separator();
                                ImGui::TextDisabled("CPK: Zn=Slate Cd=Gold Hg=Silver Cl=Green I=Violet Na=Purple C=Grey O=Red H=White Ca=Emerald Ti=Steel");
                                if (!reg.all_of<BGE::RigidBodyComponent>(selectedEntity)) {
                                    if (ImGui::Button("+ Add Jolt Convex-Hull Physics Collider")) {
                                        auto& crb = reg.emplace<BGE::RigidBodyComponent>(selectedEntity);
                                        crb.Type = BGE::RigidBodyComponent::BodyType::Dynamic;
                                        crb.BoxHalfExtents = {1.1f, 1.1f, 1.1f};
                                        consoleLogs.push_back("[Physics] Added Jolt ConvexHull collider to crystal!");
                                    }
                                } else {
                                    ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.5f, 1.0f), "[Physics] Jolt ConvexHull Collider Active");
                                }
                            }
                        }
                    }
                } else if (ImGui::Button("+ Add PBR MeshRenderer")) {
                    reg.emplace<BGE::MeshRendererComponent>(selectedEntity);
                }

                if (reg.all_of<BGE::CSharpScriptComponent>(selectedEntity)) {
                    auto& cs = reg.get<BGE::CSharpScriptComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("C# (.NET) Behaviour", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char dllBuf[512]; snprintf(dllBuf, sizeof(dllBuf), "%s", cs.AssemblyPath.c_str());
                        if (ImGui::InputText("Assembly (.dll)", dllBuf, sizeof(dllBuf))) cs.AssemblyPath = dllBuf;
                        char clsBuf[256]; snprintf(clsBuf, sizeof(clsBuf), "%s", cs.ClassName.c_str());
                        if (ImGui::InputText("Class Name", clsBuf, sizeof(clsBuf))) cs.ClassName = clsBuf;
                        if (ImGui::Button("Init CoreCLR")) {
                            std::string cfg = cs.AssemblyPath;
                            if (cfg.ends_with(".dll")) cfg = cfg.substr(0, cfg.size() - 4) + ".runtimeconfig.json";
                            csharpHost.InitializeRuntime(cfg);
                            consoleLogs.push_back("[C#] " + csharpHost.GetStatus());
                        }
                        ImGui::TextWrapped("%s", csharpHost.GetStatus().c_str());
                        ImGui::Checkbox("Active", &cs.Active);
                    }
                } else if (ImGui::Button("+ Add C# Script")) {
                    reg.emplace<BGE::CSharpScriptComponent>(selectedEntity);
                }

                if (reg.all_of<BGE::LightComponent>(selectedEntity)) {
                    auto& lc = reg.get<BGE::LightComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Light (Point / Spot)", ImGuiTreeNodeFlags_DefaultOpen)) {
                        int lt = static_cast<int>(lc.Type);
                        if (ImGui::Combo("Light Type", &lt, "Point\0Spot\0")) lc.Type = static_cast<BGE::LightComponent::LightType>(lt);
                        ImGui::ColorEdit3("Light Color", &lc.Color.r);
                        ImGui::SliderFloat("Intensity", &lc.Intensity, 0.0f, 20.0f);
                        ImGui::SliderFloat("Range", &lc.Range, 1.0f, 60.0f);
                        if (lc.Type == BGE::LightComponent::LightType::Spot) {
                            ImGui::SliderFloat("Inner Cone", &lc.InnerCutoffDeg, 1.0f, 60.0f);
                            ImGui::SliderFloat("Outer Cone", &lc.OuterCutoffDeg, 5.0f, 85.0f);
                        }
                    }
                } else if (ImGui::Button("+ Add Light")) { reg.emplace<BGE::LightComponent>(selectedEntity); }

                if (reg.all_of<BGE::AudioSourceComponent>(selectedEntity)) {
                    auto& ac = reg.get<BGE::AudioSourceComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("3D Audio Source (miniaudio)", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char aBuf[512]; snprintf(aBuf, sizeof(aBuf), "%s", ac.AudioPath.c_str());
                        if (ImGui::InputText("Audio File (.wav/.mp3)", aBuf, sizeof(aBuf))) ac.AudioPath = aBuf;
                        ImGui::SliderFloat("Volume", &ac.Volume, 0.0f, 2.0f);
                        ImGui::Checkbox("3D Spatialize", &ac.Spatialize3D);
                        ImGui::Checkbox("Loop", &ac.Loop);
                    }
                } else if (ImGui::Button("+ Add Audio Source")) { reg.emplace<BGE::AudioSourceComponent>(selectedEntity); }

                if (reg.all_of<BGE::AnimatorComponent>(selectedEntity)) {
                    auto& an = reg.get<BGE::AnimatorComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Skeletal Animator", ImGuiTreeNodeFlags_DefaultOpen)) {
                        const char* clips[] = { "Walk", "Idle" };
                        int selectedClip = an.ClipIndex;
                        if (ImGui::Combo("Animation Clip", &selectedClip, clips, 2) && selectedClip != an.ClipIndex) {
                            an.PreviousClipIndex = an.ClipIndex;
                            an.PreviousTime = an.CurrentTime;
                            an.ClipIndex = selectedClip;
                            an.ActiveClip = clips[selectedClip];
                            an.CurrentTime = 0.0f;
                            an.BlendElapsed = 0.0f;
                        }
                        ImGui::SliderFloat("Cross-Fade (s)", &an.BlendDuration, 0.05f, 1.5f);
                        ImGui::Checkbox("Show Skeleton Bone Gizmo", &showSkeletonGizmo);
                        ImGui::Checkbox("Playing", &an.Playing);
                        ImGui::SliderFloat("Speed", &an.PlaybackSpeed, 0.0f, 3.0f);
                        ImGui::SliderFloat("Timeline (s)", &an.CurrentTime, 0.0f, 10.0f);
                    }
                }

                if (reg.all_of<BGE::ParticleEmitterComponent>(selectedEntity)) {
                    auto& pe = reg.get<BGE::ParticleEmitterComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Particle Emitter", ImGuiTreeNodeFlags_DefaultOpen)) {
                        int st = static_cast<int>(pe.Style);
                        if (ImGui::Combo("Preset", &st, "Fire\0Smoke\0Sparks\0")) pe.Style = static_cast<BGE::ParticleEmitterComponent::Preset>(st);
                        ImGui::SliderFloat("Emit Rate", &pe.EmitRate, 1.0f, 300.0f);
                        ImGui::SliderFloat("Lifetime", &pe.Lifetime, 0.2f, 5.0f);
                        ImGui::SliderFloat("Speed", &pe.Speed, 0.2f, 10.0f);
                        ImGui::SliderFloat("Point Size", &pe.PointSize, 4.0f, 48.0f);
                        ImGui::Checkbox("Active", &pe.Active);
                    }
                } else if (ImGui::Button("+ Add Particle Emitter")) { reg.emplace<BGE::ParticleEmitterComponent>(selectedEntity); }

                if (reg.all_of<BGE::NavAgentComponent>(selectedEntity)) {
                    auto& na = reg.get<BGE::NavAgentComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("NavMesh Crowd Agent", ImGuiTreeNodeFlags_DefaultOpen)) {
                        ImGui::DragFloat3("Target", &na.Target.x, 0.2f);
                        ImGui::SliderFloat("Move Speed", &na.MoveSpeed, 0.5f, 10.0f);
                        ImGui::SliderFloat("Avoidance Radius", &na.AvoidanceRadius, 0.2f, 4.0f);
                        ImGui::Checkbox("Auto Patrol Waypoints", &na.AutoPatrol);
                        ImGui::Checkbox("Click Ground to Steer Agent", &clickToMoveMode);
                        if (ImGui::Button("Re-Bake NavMesh Obstacles")) navMeshSystem.BakeObstacles(activeScene);
                    }
                } else if (ImGui::Button("+ Add NavMesh Agent")) { reg.emplace<BGE::NavAgentComponent>(selectedEntity); }

                if (reg.all_of<BGE::RigidBodyComponent>(selectedEntity)) {
                    auto& rb = reg.get<BGE::RigidBodyComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Jolt RigidBody", ImGuiTreeNodeFlags_DefaultOpen)) {
                        int typeIdx = static_cast<int>(rb.Type);
                        if (ImGui::Combo("Motion Type", &typeIdx, "Static\0Dynamic\0"))
                            rb.Type = static_cast<BGE::RigidBodyComponent::BodyType>(typeIdx);
                        ImGui::DragFloat3("Box Half-Extents", &rb.BoxHalfExtents.x, 0.05f);
                    }
                } else if (ImGui::Button("+ Add RigidBody")) {
                    reg.emplace<BGE::RigidBodyComponent>(selectedEntity);
                }
            }
        }
            }
            ImGui::End();
        }

        if (showViewport) {
            if (focusWindowName && std::string_view(focusWindowName) == "3D Viewport") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("3D Viewport", &showViewport)) {
        ImVec2 vpPos = ImGui::GetCursorScreenPos();
        ImVec2 avail = ImGui::GetContentRegionAvail();
        if (avail.x > 1.0f && avail.y > 1.0f) {
            viewportRenderer.Resize(static_cast<uint32_t>(avail.x), static_cast<uint32_t>(avail.y));
        }
        bool hovered = ImGui::IsWindowHovered();
        bool rmb = ImGui::IsMouseDown(ImGuiMouseButton_Right);
        if (hovered && !rmb) {
            if (ImGui::IsKeyPressed(ImGuiKey_W)) gizmoOp = ImGuizmo::TRANSLATE;
            if (ImGui::IsKeyPressed(ImGuiKey_E)) gizmoOp = ImGuizmo::ROTATE;
            if (ImGui::IsKeyPressed(ImGuiKey_R)) gizmoOp = ImGuizmo::SCALE;
        }
        viewportRenderer.UpdateCamera(
            dt, hovered, rmb, io.MouseDelta.x, io.MouseDelta.y,
            ImGui::IsKeyDown(ImGuiKey_W), ImGui::IsKeyDown(ImGuiKey_S),
            ImGui::IsKeyDown(ImGuiKey_A), ImGui::IsKeyDown(ImGuiKey_D),
            ImGui::IsKeyDown(ImGuiKey_E), ImGui::IsKeyDown(ImGuiKey_Q)
        );
        if (g_director_cam.IsEnabled() && g_cinema_sync.HasAsset() && !rmb) {
            viewportRenderer.SetCameraPose(g_director_cam.GetCameraPosition(), g_director_cam.GetLookTarget());
        }
        g_spatial_bridge.UpdateFromScene(activeScene, viewportRenderer.GetCameraPosition(), viewportRenderer.GetCameraForward());
        ImGui::Image((ImTextureID)(intptr_t)viewportRenderer.GetColorAttachment(), avail, ImVec2(0, 1), ImVec2(1, 0));
        if (sculptMode && hovered && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGuizmo::IsUsing()) {
            ImVec2 mp = ImGui::GetMousePos();
            float nx = ((mp.x - vpPos.x) / avail.x) * 2.0f - 1.0f;
            float ny = 1.0f - ((mp.y - vpPos.y) / avail.y) * 2.0f;
            glm::mat4 invVP = glm::inverse(viewportRenderer.GetProjectionMatrix() * viewportRenderer.GetViewMatrix());
            glm::vec4 nearW = invVP * glm::vec4(nx, ny, -1.0f, 1.0f); nearW /= nearW.w;
            glm::vec4 farW  = invVP * glm::vec4(nx, ny,  1.0f, 1.0f); farW  /= farW.w;
            glm::vec3 rd = glm::normalize(glm::vec3(farW - nearW));
            if (std::abs(rd.y) > 0.001f) {
                float tHit = -nearW.y / rd.y;
                if (tHit > 0.0f) {
                    glm::vec3 hit = glm::vec3(nearW) + rd * tHit;
                    float dir = ImGui::GetIO().KeyShift ? -1.0f : 1.0f;
                    terrainSystem.Sculpt(hit, brushRadius, brushStrength * dir * dt * 8.0f);
                }
            }
        }
        BGE::RenderViewportOverlays(
            activeScene, viewportRenderer, selectedEntity,
            showSkeletonGizmo, clickToMoveMode, hovered, vpPos, avail
        );
        {
            std::lock_guard<std::mutex> lock(activeScene.Mutex());
            auto& reg = activeScene.Registry();
            if (selectedEntity != entt::null && reg.valid(selectedEntity) && reg.all_of<BGE::TransformComponent>(selectedEntity)) {
                auto& tc = reg.get<BGE::TransformComponent>(selectedEntity);
                ImGuizmo::SetOrthographic(false); ImGuizmo::SetDrawlist();
                ImGuizmo::SetRect(vpPos.x, vpPos.y, avail.x, avail.y);
                glm::mat4 view = viewportRenderer.GetViewMatrix();
                glm::mat4 proj = viewportRenderer.GetProjectionMatrix();
                glm::mat4 model = tc.GetTransform();
                ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(proj), gizmoOp, ImGuizmo::LOCAL, glm::value_ptr(model));
                if (ImGuizmo::IsUsing()) {
                    float tr[3], rt[3], sc[3];
                    ImGuizmo::DecomposeMatrixToComponents(glm::value_ptr(model), tr, rt, sc);
                    tc.Position = {tr[0], tr[1], tr[2]}; tc.Rotation = {rt[0], rt[1], rt[2]}; tc.Scale = {sc[0], sc[1], sc[2]};
                }
            }
        }
        ImGuizmo::SetOrthographic(false); ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(vpPos.x, vpPos.y, avail.x, avail.y);
        s_FurnishingsPanel.RenderGizmoOverlay(viewportRenderer.GetViewMatrix(), viewportRenderer.GetProjectionMatrix(), activeScene, viewportRenderer);
            }
            ImGui::End();
        }

        if (showAssetBrowser) {
            if (focusWindowName && std::string_view(focusWindowName) == "Asset Browser") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Asset Browser", &showAssetBrowser)) {
        {
            static int s_SupercellDim = 1;
            if (assetDir.has_parent_path() && ImGui::Button(".. (Up)")) assetDir = assetDir.parent_path();
            ImGui::SameLine(); ImGui::Text("Folder: %s", assetDir.string().c_str());
            ImGui::Text("CIF Supercell:");
            ImGui::SameLine(); if (ImGui::RadioButton("1x1x1", s_SupercellDim == 1)) s_SupercellDim = 1;
            ImGui::SameLine(); if (ImGui::RadioButton("2x2x2", s_SupercellDim == 2)) s_SupercellDim = 2;
            ImGui::SameLine(); if (ImGui::RadioButton("3x3x3", s_SupercellDim == 3)) s_SupercellDim = 3;
            ImGui::Separator();
            for (const auto& entry : fs::directory_iterator(assetDir)) {
                std::string name = entry.path().filename().string();
                if (name.starts_with(".") || name == "build") continue;
                bool isDir = entry.is_directory();
                std::string label = (isDir ? "[DIR] " : "[FILE] ") + name;
                if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0)) {
                    if (isDir) { assetDir = entry.path(); }
                    else {
                        std::string ext = entry.path().extension().string();
                        std::string fullPath = entry.path().string();
                        if (ext == ".cif") {
                            std::string scTag = std::to_string(s_SupercellDim) + "x" + std::to_string(s_SupercellDim) + "x" + std::to_string(s_SupercellDim);
                            std::string outBdb = fullPath + "." + scTag + ".bdb";
                            std::string dims = std::to_string(s_SupercellDim) + " " + std::to_string(s_SupercellDim) + " " + std::to_string(s_SupercellDim);
                            std::string cmd = "PYTHONPATH=../BriansAssetGenerator python3 ../BriansAssetGenerator/bag/cif_importer.py \"" + fullPath + "\" \"" + outBdb + "\" " + dims;
                            int rc = std::system(cmd.c_str());
                            if (rc == 0 && fs::exists(outBdb)) {
                                fullPath = outBdb;
                                ext = ".bdb";
                                consoleLogs.push_back("[CIF Importer] Converted & loaded: " + name);
                            } else {
                                consoleLogs.push_back("[CIF Importer] Failed to convert: " + name);
                            }
                        }
                        if (ext == ".glb" || ext == ".gltf" || ext == ".bdb") {
                            auto e = activeScene.CreateEntity(entry.path().stem().string());
                            if (ext == ".bdb") {
                                activeScene.Registry().get<BGE::TransformComponent>(e).Position = {0.0f, 3.2f, 0.0f};
                                auto& crb = activeScene.Registry().emplace<BGE::RigidBodyComponent>(e);
                                crb.Type = BGE::RigidBodyComponent::BodyType::Dynamic;
                                crb.BoxHalfExtents = {1.1f, 1.1f, 1.1f};
                                if (fs::exists("Sandbox/Crystals/crystal_lattice_vibration.lua")) {
                                    auto& csc = activeScene.Registry().emplace<BGE::ScriptComponent>(e);
                                    csc.ScriptPath = "Sandbox/Crystals/crystal_lattice_vibration.lua";
                                    csc.Active = true;
                                }
                            }
                            auto& mc = activeScene.Registry().emplace<BGE::MeshRendererComponent>(e);
                            mc.AssetPath = fullPath;
                            auto mesh = (ext == ".bdb") ? brians_engine::ddg::LoadBdbAsPbrMesh(fullPath) : BGE::GLBAssetLoader::LoadGLTFOrGLB(fullPath);
                            if (mesh.Valid) {
                                mc.Loaded = true; mc.BaseColor = mesh.BaseColorFactor;
                                mc.HasAlbedoTex = mesh.AlbedoTexture.Valid;
                                mc.Metallic = mesh.MetallicFactor; mc.Roughness = mesh.RoughnessFactor;
                                viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(e), mesh);
                            }
                            selectedEntity = e;
                            consoleLogs.push_back("[AssetBrowser] Spawned GLB: " + name);
                        } else if (ext == ".lua" && selectedEntity != entt::null) {
                            auto& sc = activeScene.Registry().get_or_emplace<BGE::ScriptComponent>(selectedEntity);
                            sc.ScriptPath = fullPath; sc.Active = true;
                            consoleLogs.push_back("[AssetBrowser] Attached Lua: " + name);
                        } else if (ext == ".dll" && selectedEntity != entt::null) {
                            auto& cs = activeScene.Registry().get_or_emplace<BGE::CSharpScriptComponent>(selectedEntity);
                            cs.AssemblyPath = fullPath; cs.Active = true;
                            consoleLogs.push_back("[AssetBrowser] Attached C# DLL: " + name);
                        } else if (name.ends_with(".prefab.json")) {
                            auto pe = BGE::PrefabSystem::InstantiatePrefab(activeScene, fullPath, {0.0f, 1.2f, 0.0f});
                            if (pe != entt::null) { selectedEntity = pe; consoleLogs.push_back("[Prefab] Spawned " + name); }
                        } else if (name.ends_with(".bge.json")) {
                            BGE::SceneSerializer s(activeScene);
                            if (s.DeserializeFromJSON(fullPath)) consoleLogs.push_back("[AssetBrowser] Loaded scene: " + name);
                        }
                    }
                }
            }
        }
            }
            ImGui::End();
        }

        if (showAiGenerator) {
            if (focusWindowName && std::string_view(focusWindowName) == "AI Scene Generator") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("AI Scene Generator", &showAiGenerator)) {
        {
            ImGui::InputText("##AIPrompt", aiPromptBuf, sizeof(aiPromptBuf));
            ImGui::SameLine();
            if (ImGui::Button("Generate Scene") || (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter))) {
                httplib::Client cli("127.0.0.1", 8090);
                std::string payload = std::string("{\"prompt\":\"") + aiPromptBuf + "\"}";
                if (auto res = cli.Post("/api/ai/prompt", payload, "application/json")) {
                    consoleLogs.push_back("[AI Generator] " + res->body);
                }
            }
            ImGui::TextDisabled("Try: 'spawn 3 neon lights', 'build metallic tower', or 'lua:print(123)'");
        }
            }
            ImGui::End();
        }

        if (showTerrainPostFx) {
            if (focusWindowName && std::string_view(focusWindowName) == "Terrain & Post-FX") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Terrain & Post-FX", &showTerrainPostFx)) {
        {
            if (ImGui::CollapsingHeader("Terrain & Foliage Brush", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Enable Terrain Sculpt (LMB=Raise, Shift+LMB=Lower)", &sculptMode);
                ImGui::SliderFloat("Brush Radius", &brushRadius, 1.0f, 12.0f);
                ImGui::SliderFloat("Brush Strength", &brushStrength, 0.05f, 1.5f);
                if (ImGui::Button("Scatter 250 Grass/Foliage")) { terrainSystem.ScatterFoliage(250); consoleLogs.push_back("[Terrain] Scattered 250 foliage instances"); }
                ImGui::SameLine();
                if (ImGui::Button("Clear Foliage")) terrainSystem.ClearFoliage();
            }
            if (ImGui::CollapsingHeader("Post-Processing (HDR / ACES / FXAA)", ImGuiTreeNodeFlags_DefaultOpen)) {
                auto& pp = viewportRenderer.PostProcess();
                ImGui::Checkbox("HDR Bloom", &pp.EnableBloom);
                ImGui::Checkbox("ACES Filmic Tone Mapping", &pp.EnableACES);
                ImGui::Checkbox("FXAA Anti-Aliasing", &pp.EnableFXAA);
                ImGui::SliderFloat("Exposure", &pp.Exposure, 0.2f, 3.0f);
                ImGui::SliderFloat("Bloom Threshold", &pp.BloomThreshold, 0.2f, 3.0f);
                ImGui::SliderFloat("Bloom Intensity", &pp.BloomIntensity, 0.0f, 1.5f);
            }
        }
            }
            ImGui::End();
        }

        if (showProfiler) {
            if (focusWindowName && std::string_view(focusWindowName) == "Profiler & Frame Debugger") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Profiler & Frame Debugger", &showProfiler)) {
        {
            const auto& st = viewportRenderer.GetStats();
            float fps = (dt > 0.0001f) ? (1.0f / dt) : 0.0f;
            fpsHistory[fpsOffset] = fps;
            fpsOffset = (fpsOffset + 1) % 90;
            ImGui::Text("FPS: %.1f (%.2f ms/frame)", fps, dt * 1000.0f);
            ImGui::PlotLines("##FPSPlot", fpsHistory, 90, fpsOffset, nullptr, 0.0f, 144.0f, ImVec2(-1, 48));
            ImGui::Separator();
            ImGui::Text("Draw Calls: %u | Active Particles: %u", st.DrawCalls, st.ActiveParticles);
            ImGui::Text("Sky + Terrain Pass:  %.3f ms", st.SkyTerrainMs);
            ImGui::Text("Multi-Light PBR Pass:%.3f ms", st.PBRPassMs);
            ImGui::Text("Particle Pass:       %.3f ms", st.ParticlePassMs);
            ImGui::Text("HDR Post-FX Pass:    %.3f ms", st.PostFXMs);
            ImGui::Text("NavMesh Walkable Cells: %d", navMeshSystem.GetWalkableCellCount());
        }
            }
            ImGui::End();
        }

        if (showConsole) {
            if (focusWindowName && std::string_view(focusWindowName) == "Console") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Console", &showConsole)) {
        for (const auto& line : consoleLogs) ImGui::TextUnformatted(line.c_str());
            }
            ImGui::End();
        }

            static BGE::AssetGenPanel s_AssetGenPanel;
    BGE::SetupAndRenderAssetGenPanel(s_AssetGenPanel, activeScene, viewportRenderer);
    s_FurnishingsPanel.OnImGuiRender(activeScene, viewportRenderer);
    
        {
            auto now = std::chrono::high_resolution_clock::now();
            float dtMs = std::chrono::duration<float, std::milli>(now - s_LastFrameTime).count();
            s_LastFrameTime = now;
            BGE::FrameProfileStats pStats{};
            pStats.frameTimeMs = (dtMs > 0.01f && dtMs < 500.0f) ? dtMs : 16.67f;
            s_ProfilerPanel.RecordFrame(pStats);
            s_ProfilerPanel.OnImGuiRender();
        }
        g_cinema_panel.OnSpawnEnsembleCast = [&](const bge::cinema::CinemaSceneAsset& a) { bge::ai::CinemaNpcEcsSystem::SpawnEnsembleCast(activeScene, a); };
        g_cinema_panel.Render();
                generativeGamingPanel.OnImGuiRender();
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.11f, 0.12f, 0.14f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        {
            int fb_w = 0, fb_h = 0;
            glfwGetFramebufferSize(window, &fb_w, &fb_h);
            g_viewport_streamer.CaptureFromActiveFramebuffer(fb_w, fb_h);
        }
        glfwSwapBuffers(window);
    }

    aiBridge.Stop();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    g_spatial_bridge.Stop();
    g_viewport_streamer.Stop();
    g_cinema_sync.Stop();
        BriansEngine::AI::GenerativeGamingBridge::Get().Stop();
return 0;
}
