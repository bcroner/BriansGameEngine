#include "Platform/GL.hpp"
#include "Platform/Input.hpp"
#include "imgui.h"
#include "imgui_internal.h" // DockBuilder
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "ImGuizmo.h"
#include "AI/CinemaNpcEcsSystem.hpp"
#include "AI/SceneCommands.hpp"
#include "Audio/SpatialAudioEngine.hpp"
#include "Cinema/SpatialAudioBridge.hpp"
#include "Cinema/ViewportFrameStreamer.hpp"
#include "ECS/Components.hpp"
#include "ECS/Scene.hpp"
#include "Editor/AssetGenIntegration.hpp"
#include "Editor/ViewportOverlays.hpp"
#include "Export/GameExporter.hpp"
#include "Gameplay/CompanionLinks.hpp"
#include "Gameplay/PlaySession.hpp"
#include "Panels/GenerativeCinemaPanel.hpp"
#include "Panels/GenerativeGamingPanel.hpp"
#include "Panels/ProfilerPanel.hpp"
#if defined(BGE_HAS_BRIANS_FURNISHINGS)
#include "Panels/FurnishingsPanel.hpp"
#endif
#if defined(BGE_HAS_FURNITURE_STUDIO)
#include "Tools/FurnitureStudioHost.hpp"
#endif
#include "Renderer/ViewportRenderer.hpp"
#include "Scripting/AIBridgeServer.hpp"
#include "Serialization/ComponentJson.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "Serialization/PrefabSystem.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Tools/ModelingToolLauncher.hpp"
#include "World/TerrainSystem.hpp"
#include "generative_bridge/BdbPbrBridge.hpp"
#include <stb_image_write.h>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct EditorOptions {
    fs::path Executable;
    std::string Scene;       // opened at startup
    std::string Screenshot;  // with Frames: saves the window and exits (used for automated checks)
    int Frames = 0;
    bool Play = false;
    bool Furniture = false;  // open in the Furniture Studio
    std::string Design;      // with a .bfd.json design
};

int RunEditor(GLFWwindow* window, const EditorOptions& options);

// First-run window arrangement. After that ImGui remembers what the user did in imgui.ini.
void BuildDefaultLayout(ImGuiID dockspace) {
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, ImGui::GetMainViewport()->WorkSize);
    ImGuiID centre = dockspace;
    const ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.18f, nullptr, &centre);
    ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.30f, nullptr, &centre);
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.27f, nullptr, &centre);
    const ImGuiID rightLower = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.42f, nullptr, &right);
    ImGui::DockBuilderDockWindow("3D Viewport", centre);
    ImGui::DockBuilderDockWindow("Scene Hierarchy", left);
    ImGui::DockBuilderDockWindow("Inspector", right);
    for (const char* w : {"Terrain & Post-FX", "Generative Cinema", "GenerativeGaming Telemetry", "BriansFurnishings CAD"}) ImGui::DockBuilderDockWindow(w, rightLower);
    for (const char* w : {"Console", "Asset Browser", "AI Scene Generator", "AI 3D Asset Generator", "Profiler & Frame Debugger", "Profiler & Audio Debugger"}) ImGui::DockBuilderDockWindow(w, bottom);
    ImGui::DockBuilderFinish(dockspace);
}

} // namespace

int main(int argc, char** argv) {
    EditorOptions options;
    options.Executable = argv[0];
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--frames" && i + 1 < argc) options.Frames = std::atoi(argv[++i]);
        else if (a == "--screenshot" && i + 1 < argc) options.Screenshot = argv[++i];
        else if (a == "--play") options.Play = true;
        else if (a == "--furniture") options.Furniture = true;
        else if (a.ends_with(".bfd.json")) { options.Furniture = true; options.Design = a; }
        else options.Scene = a;
    }

    glfwSetErrorCallback([](int, const char* m) { std::cerr << "[Window] " << m << "\n"; });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    GLFWwindow* window = glfwCreateWindow(1600, 960, "BriansGameEngine IDE (AGPL-3.0)", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    if (!BGE::Platform::LoadGL(glfwGetProcAddress)) {
        std::cerr << "[Editor] OpenGL 3.3 is required\n";
        glfwTerminate();
        return 1;
    }
    glfwSwapInterval(options.Frames > 0 ? 0 : 1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    const int result = RunEditor(window, options); // everything that owns GL objects is gone when this returns

    BGE::SpatialAudioEngine::Get().Shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}

namespace {

int RunEditor(GLFWwindow* window, const EditorOptions& options) {
    ImGuiIO& io = ImGui::GetIO();
    BGE::Scene activeScene("MainLevel");
    BGE::ViewportRenderer viewportRenderer;
    BGE::TerrainSystem terrainSystem(64, 40.0f);
    BGE::PlaySession session(activeScene);
    BGE::SceneSnapshot playSnapshot;
    BGE::AIBridgeServer aiBridge(activeScene, session.Scripts(), 8090);
    std::vector<std::string> consoleLogs;
    auto log = [&consoleLogs](const std::string& line) {
        consoleLogs.push_back(line);
        if (consoleLogs.size() > 2000) consoleLogs.erase(consoleLogs.begin(), consoleLogs.begin() + 500);
    };
    session.Api().LogSink = log;
    // Typing in a text box should not also drive the game.
    session.Api().KeyDown = [window](const std::string& k) { return !ImGui::GetIO().WantTextInput && BGE::Platform::IsKeyDown(window, k); };
    session.Api().MouseDown = [window](int b) { return b >= 0 && b <= GLFW_MOUSE_BUTTON_LAST && glfwGetMouseButton(window, b) == GLFW_PRESS; };
    BGE::ConnectGenerativeGaming(session.Api());

    BriansEngine::AI::GenerativeGamingBridge::Get().Start();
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
    BGE::ProfilerPanel profilerPanel;
    BGE::AssetGenPanel assetGenPanel;
#if defined(BGE_HAS_BRIANS_FURNISHINGS)
    BGE::FurnishingsPanel furnishingsPanel;
#endif
    float fpsHistory[90] = {0}; int fpsOffset = 0;
    char aiPromptBuf[512] = "spawn 3 neon lights";
    float brushRadius = 3.5f, brushStrength = 0.25f;
    bool sculptMode = false;
    bool showSkeletonGizmo = true;
    bool clickToMoveMode = true;
    if (!aiBridge.Start()) log("[AI Bridge] Port 8090 is in use, so the local HTTP API is off");

    auto floorEnt = activeScene.CreateEntity("Ground_Floor");
    auto& floorTc = activeScene.Registry().get<BGE::TransformComponent>(floorEnt);
    floorTc.Position = {0.0f, -0.5f, 0.0f}; floorTc.Scale = {12.0f, 1.0f, 12.0f};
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
    fs::path assetDir = fs::exists("Sandbox") ? fs::absolute("Sandbox") : fs::current_path();
    ImGuizmo::OPERATION gizmoOp = ImGuizmo::TRANSLATE;
    bool isPlaying = false;
    bool resetLayout = false;
    log("[BGE] BriansGameEngine ready");
    log("[C#] " + session.CSharp().GetStatus());
    log("[Controls] W/E/R = Gizmos | RMB + WASD = Fly Camera | F5 = Play/Stop | Ctrl/Cmd+S = Save | Delete = Remove entity");
    char scenePathBuf[512] = "scene.bge.json";

    auto setPlaying = [&](bool play) {
        if (play == isPlaying) return;
        if (play) {
            playSnapshot.Capture(activeScene);
            session.Start(&terrainSystem);
        } else {
            session.Stop();
            playSnapshot.Restore(activeScene);
        }
        isPlaying = play;
        log(play ? "[Play] Started" : "[Play] Stopped; the scene is back to how it was");
    };
    auto loadScene = [&](const std::string& path) {
        setPlaying(false);
        BGE::SceneSerializer s(activeScene, &terrainSystem);
        if (!s.DeserializeFromJSON(path)) { log("[Scene] " + s.GetError()); return false; }
        selectedEntity = entt::null;
        session.Particles().Clear();
        snprintf(scenePathBuf, sizeof(scenePathBuf), "%s", path.c_str());
        log("[Scene] Loaded " + path);
        return true;
    };
    auto saveScene = [&]() {
        if (isPlaying) { log("[Scene] Stop playing before saving"); return; }
        BGE::SceneSerializer s(activeScene, &terrainSystem);
        log(s.SerializeToJSON(scenePathBuf) ? std::string("[Scene] Saved ") + scenePathBuf : "[Scene] " + s.GetError());
    };
    auto duplicateSelected = [&]() {
        auto& reg = activeScene.Registry();
        if (selectedEntity == entt::null || !reg.valid(selectedEntity)) return;
        const auto j = BGE::EntityToJson(reg, selectedEntity);
        const auto copy = activeScene.CreateEntity(reg.get<BGE::TagComponent>(selectedEntity).Tag + "_Copy");
        const std::string name = reg.get<BGE::TagComponent>(copy).Tag;
        BGE::ApplyEntityJson(reg, copy, j);
        reg.get<BGE::TagComponent>(copy).Tag = name;
        reg.get<BGE::TransformComponent>(copy).Position.x += 1.0f;
        selectedEntity = copy;
    };
    auto deleteSelected = [&]() {
        if (selectedEntity == entt::null || !activeScene.Registry().valid(selectedEntity)) return;
        activeScene.DestroyEntity(selectedEntity);
        selectedEntity = entt::null;
    };
    if (!options.Scene.empty()) loadScene(options.Scene);
    if (options.Play) setPlaying(true);
#if defined(BGE_HAS_FURNITURE_STUDIO)
    BGE::FurnitureStudioHost furnitureStudio(activeScene, viewportRenderer, furnishingsPanel, selectedEntity);
    // Stop first: Stop puts the scene back, which would undo anything the Studio adds.
    auto openStudio = [&](const std::string& design) { setPlaying(false); furnitureStudio.Open(design); };
    furnishingsPanel.OpenStudio = [&] { openStudio(""); };
    if (options.Furniture) openStudio(options.Design);
#endif
    auto saveScreenshot = [&](int w, int h) {
        if (options.Screenshot.empty()) return;
        std::vector<unsigned char> px(static_cast<size_t>(w) * h * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
        stbi_flip_vertically_on_write(1);
        stbi_write_png(options.Screenshot.c_str(), w, h, 3, px.data(), w * 3);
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

    for (int frame = 0; !glfwWindowShouldClose(window); ++frame) {
        glfwPollEvents();
        const double now = glfwGetTime();
        const float dt = options.Frames > 0 ? 1.0f / 60.0f : static_cast<float>(now - lastTime);
        lastTime = now;

        // Held for the whole frame, so the AI bridge's web thread only edits the scene between frames.
        std::unique_lock frameLock(activeScene.Mutex());

#if defined(BGE_HAS_FURNITURE_STUDIO)
        // The Studio takes over the whole window, so the game view rests meanwhile.
        if (furnitureStudio.IsOpen()) {
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            furnitureStudio.Draw();
            ImGui::Render();
            int w, h;
            glfwGetFramebufferSize(window, &w, &h);
            glViewport(0, 0, w, h);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (options.Frames > 0 && frame + 1 >= options.Frames) { saveScreenshot(w, h); break; }
            frameLock.unlock();
            glfwSwapBuffers(window);
            continue;
        }
#endif

        const bool cinemaLive = g_cinema_sync.HasAsset();
        if (isPlaying) {
            bge::ai::CinemaNpcEcsSystem::Update(activeScene, g_cinema_protag_ai, g_cinema_antag_ai, dt, cinemaLive);
            if (cinemaLive) {
                const auto live_asset = g_cinema_sync.GetLatestAsset();
                bge::ai::CinemaNpcEcsSystem::ApplyWorldConstraints(activeScene, live_asset.narrative_matrix.propagated_constraints, dt);
                bge::ai::CinemaNpcEcsSystem::EnforceBigArchTrajectories(activeScene, live_asset, dt);
                g_director_cam.Update(activeScene, live_asset, dt);
                bge::ai::CinemaNpcEcsSystem::ApplyRemoteGccInput(activeScene, g_cinema_sync.GetLatestGccInput(), g_director_cam.GetFocalTargetRole());
            }
            session.Update(dt, viewportRenderer.GetCameraPosition(), viewportRenderer.GetCameraForward());
        }
        session.Particles().Update(activeScene, dt);
        // Untouched terrain is a flat plane that would flicker against a scene's own floor.
        viewportRenderer.Render(activeScene, dt, isPlaying, terrainSystem.HasContent() || sculptMode ? &terrainSystem : nullptr, &session.Particles());

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();
        const ImGuiID dockspace = ImGui::GetID("EditorDockSpace");
        if (resetLayout || !ImGui::DockBuilderGetNode(dockspace)) { BuildDefaultLayout(dockspace); resetLayout = false; }
        ImGui::DockSpaceOverViewport(dockspace, ImGui::GetMainViewport());

        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) setPlaying(!isPlaying);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) saveScene(); // Cmd+S on macOS
        if (!io.WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) deleteSelected();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) duplicateSelected();
        }

        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("New Scene")) {
                    setPlaying(false);
                    activeScene.Clear();
                    activeScene.SetName("UntitledScene");
                    terrainSystem.Reset();
                    session.Particles().Clear();
                    selectedEntity = entt::null;
                }
                ImGui::SetNextItemWidth(260.0f);
                ImGui::InputText("##ScenePath", scenePathBuf, sizeof(scenePathBuf));
                if (ImGui::MenuItem("Save Scene", "Ctrl+S")) saveScene();
                if (ImGui::MenuItem("Load Scene")) loadScene(scenePathBuf);
                ImGui::Separator();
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
                    if (loadScene(BGE::ResolveAssetPath("Sandbox/ArenaWaveShooter/arena_wave_shooter.bge.json"))) log("[Arena] Press Play: WASD moves, Space fires, Left Shift dashes");
                }
                if (ImGui::MenuItem("Export WebAssembly / WebGL2 Build (WebBuild/)", nullptr, false, !isPlaying)) {
                    // The build script preloads the exported folder and compiles with Emscripten.
                    const auto data = BGE::ExportStandaloneGame(activeScene, &terrainSystem, "WebBuild/game", {});
                    log("[WebExport] " + data.Message);
                    if (data.Ok) {
                        const int rc = std::system("bash Web/build_web.sh WebBuild/game");
                        log(rc == 0 ? "[WebExport] Built WebBuild/index.html. Run: python3 -m http.server 8080 -d WebBuild"
                                    : "[WebExport] Emscripten build failed (see the terminal). Install it with: brew install emscripten");
                    }
                }
                if (ImGui::MenuItem("Export Standalone Build (ExportedGame/)", nullptr, false, !isPlaying))
                    log("[Export] " + BGE::ExportStandaloneGame(activeScene, &terrainSystem, "ExportedGame", BGE::FindPlayerExecutable(options.Executable)).Message);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("GameObject")) {
                if (ImGui::MenuItem("Create Cube Entity")) {
                    selectedEntity = activeScene.CreateEntity("Cube_Object");
                    activeScene.Registry().get<BGE::TransformComponent>(selectedEntity).Position = {0.0f, 3.0f, 0.0f};
                    activeScene.Registry().emplace<BGE::MeshRendererComponent>(selectedEntity);
                }
                for (const char* shape : {"Sphere", "Capsule"}) {
                    if (!ImGui::MenuItem((std::string("Create ") + shape + " Entity").c_str())) continue;
                    selectedEntity = activeScene.CreateEntity(std::string(shape) + "_Object");
                    activeScene.Registry().get<BGE::TransformComponent>(selectedEntity).Position = {0.0f, 3.0f, 0.0f};
                    activeScene.Registry().emplace<BGE::MeshRendererComponent>(selectedEntity).AssetPath = std::string("Primitives/") + shape;
                }
                if (ImGui::MenuItem("Create Empty Entity")) selectedEntity = activeScene.CreateEntity("Empty");
                ImGui::Separator();
                const bool hasSelection = selectedEntity != entt::null && activeScene.Registry().valid(selectedEntity);
                if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, hasSelection)) duplicateSelected();
                if (ImGui::MenuItem("Delete", "Del", false, hasSelection)) deleteSelected();
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Tools")) {
                if (ImGui::MenuItem("Open BWGF 3D Modeler")) {
                    std::string status;
                    bge::ModelingToolLauncher::Launch(status);
                    log("[Modeler] " + status);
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
#if defined(BGE_HAS_BRIANS_FURNISHINGS)
                ImGui::MenuItem("Room Planner", nullptr, &furnishingsPanel.Visible);
#endif
                ImGui::Separator();
                if (ImGui::MenuItem("Reset Layout")) resetLayout = true;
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
#if defined(BGE_HAS_FURNITURE_STUDIO)
            if (ImGui::Button("Furniture Studio")) openStudio("");
#endif
            ImGui::Separator();
            if (ImGui::RadioButton("Move (W)", gizmoOp == ImGuizmo::TRANSLATE)) gizmoOp = ImGuizmo::TRANSLATE;
            if (ImGui::RadioButton("Rotate (E)", gizmoOp == ImGuizmo::ROTATE)) gizmoOp = ImGuizmo::ROTATE;
            if (ImGui::RadioButton("Scale (R)", gizmoOp == ImGuizmo::SCALE)) gizmoOp = ImGuizmo::SCALE;
            ImGui::Separator();
            if (ImGui::Button(isPlaying ? "Stop (F5)" : "Play (F5)")) setPlaying(!isPlaying);
            ImGui::EndMainMenuBar();
        }

        if (showHierarchy) {
            if (focusWindowName && std::string_view(focusWindowName) == "Scene Hierarchy") {
                ImGui::SetNextWindowFocus();
                focusWindowName = nullptr;
            }
            if (ImGui::Begin("Scene Hierarchy", &showHierarchy)) {
        {
            std::lock_guard lock(activeScene.Mutex());
            auto view = activeScene.Registry().view<BGE::TagComponent>();
            for (auto entity : view) {
                const auto& tag = view.get<BGE::TagComponent>(entity).Tag;
                if (ImGui::Selectable((tag + "##" + std::to_string(static_cast<uint32_t>(entity))).c_str(), selectedEntity == entity)) selectedEntity = entity;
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
            std::lock_guard lock(activeScene.Mutex());
            auto& reg = activeScene.Registry();
            if (selectedEntity != entt::null && reg.valid(selectedEntity)) {
                auto& tag = reg.get<BGE::TagComponent>(selectedEntity).Tag;
                char buf[256]; snprintf(buf, sizeof(buf), "%s", tag.c_str());
                if (ImGui::InputText("Name", buf, sizeof(buf))) tag = buf;
                auto& group = reg.get<BGE::TagComponent>(selectedEntity).Group;
                char groupBuf[128]; snprintf(groupBuf, sizeof(groupBuf), "%s", group.c_str());
                if (ImGui::InputText("Tag (Player, Enemy, ...)", groupBuf, sizeof(groupBuf))) group = groupBuf;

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
                            auto mesh = BGE::LoadMeshAsset(mc.AssetPath);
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
                        ImGui::DragFloat3("Emissive", &mc.Emissive.x, 0.02f, 0.0f, 20.0f);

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

                if (reg.all_of<BGE::ScriptComponent>(selectedEntity)) {
                    auto& sc = reg.get<BGE::ScriptComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Lua Script", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char luaBuf[512]; snprintf(luaBuf, sizeof(luaBuf), "%s", sc.ScriptPath.c_str());
                        if (ImGui::InputText("Script (.lua)", luaBuf, sizeof(luaBuf))) sc.ScriptPath = luaBuf;
                        ImGui::Checkbox("Active##Lua", &sc.Active);
                        ImGui::SameLine();
                        if (ImGui::Button("Remove##Lua")) reg.remove<BGE::ScriptComponent>(selectedEntity);
                    }
                } else if (ImGui::Button("+ Add Lua Script")) {
                    reg.emplace<BGE::ScriptComponent>(selectedEntity);
                }

                if (reg.all_of<BGE::CSharpScriptComponent>(selectedEntity)) {
                    auto& cs = reg.get<BGE::CSharpScriptComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("C# (.NET) Behaviour", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char dllBuf[512]; snprintf(dllBuf, sizeof(dllBuf), "%s", cs.AssemblyPath.c_str());
                        if (ImGui::InputText("Assembly (.dll)", dllBuf, sizeof(dllBuf))) cs.AssemblyPath = dllBuf;
                        char clsBuf[256]; snprintf(clsBuf, sizeof(clsBuf), "%s", cs.ClassName.c_str());
                        if (ImGui::InputText("Class Name", clsBuf, sizeof(clsBuf))) cs.ClassName = clsBuf;
                        ImGui::TextWrapped("%s", session.CSharp().GetStatus().c_str());
                        ImGui::Checkbox("Active##CSharp", &cs.Active);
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
                        const auto* skeleton = viewportRenderer.GetEntitySkeleton(static_cast<uint32_t>(selectedEntity));
                        if (ImGui::BeginCombo("Animation Clip", an.ActiveClip.c_str())) {
                            // The renderer sees the new name and cross-fades to it.
                            if (skeleton) for (const auto& clip : skeleton->Clips)
                                if (ImGui::Selectable(clip.Name.c_str(), clip.Name == an.ActiveClip)) an.ActiveClip = clip.Name;
                            ImGui::EndCombo();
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
                        ImGui::SliderFloat("Speed##Particles", &pe.Speed, 0.2f, 10.0f);
                        ImGui::SliderFloat("Point Size", &pe.PointSize, 4.0f, 48.0f);
                        ImGui::Checkbox("Active##Particles", &pe.Active);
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
                        if (ImGui::Button("Re-Bake NavMesh Obstacles")) session.NavMesh().BakeObstacles(activeScene);
                    }
                } else if (ImGui::Button("+ Add NavMesh Agent")) { reg.emplace<BGE::NavAgentComponent>(selectedEntity); }

                if (reg.all_of<BGE::RigidBodyComponent>(selectedEntity)) {
                    auto& rb = reg.get<BGE::RigidBodyComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Jolt RigidBody", ImGuiTreeNodeFlags_DefaultOpen)) {
                        int typeIdx = static_cast<int>(rb.Type);
                        if (ImGui::Combo("Motion Type", &typeIdx, "Static\0Dynamic\0Kinematic\0"))
                            rb.Type = static_cast<BGE::RigidBodyComponent::BodyType>(typeIdx);
                        ImGui::DragFloat3("Box Half-Extents", &rb.BoxHalfExtents.x, 0.05f, 0.01f, 1000.0f);
                        if (ImGui::Button("Fit to Scale") && reg.all_of<BGE::TransformComponent>(selectedEntity))
                            rb.BoxHalfExtents = glm::abs(reg.get<BGE::TransformComponent>(selectedEntity).Scale) * 0.5f;
                        ImGui::DragFloat("Mass (kg)", &rb.Mass, 0.1f, 0.001f, 100000.0f);
                        ImGui::SliderFloat("Friction", &rb.Friction, 0.0f, 1.5f);
                        ImGui::SliderFloat("Bounciness", &rb.Restitution, 0.0f, 1.0f);
                        ImGui::SliderFloat("Gravity Factor", &rb.GravityFactor, 0.0f, 2.0f);
                        ImGui::Checkbox("Lock Rotation", &rb.LockRotation);
                        ImGui::SameLine();
                        ImGui::Checkbox("Trigger Only", &rb.IsSensor);
                        if (isPlaying) ImGui::TextDisabled("Changes apply the next time you press Play");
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
        if (isPlaying && cinemaLive && g_director_cam.IsEnabled() && !rmb) {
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
            std::lock_guard lock(activeScene.Mutex());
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
#if defined(BGE_HAS_BRIANS_FURNISHINGS)
        ImGuizmo::SetOrthographic(false); ImGuizmo::SetDrawlist();
        ImGuizmo::SetRect(vpPos.x, vpPos.y, avail.x, avail.y);
        furnishingsPanel.RenderGizmoOverlay(viewportRenderer.GetViewMatrix(), viewportRenderer.GetProjectionMatrix(), activeScene, viewportRenderer);
#endif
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
            std::error_code dirError;
            std::vector<fs::directory_entry> entries;
            for (const auto& entry : fs::directory_iterator(assetDir, dirError)) entries.push_back(entry);
            std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
                std::error_code ec;
                const bool da = a.is_directory(ec), db = b.is_directory(ec);
                return da != db ? da : a.path().filename() < b.path().filename();
            });
            for (const auto& entry : entries) {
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
                            auto mesh = BGE::LoadMeshAsset(fullPath);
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
                            loadScene(fullPath);
                            break; // the folder listing may be stale now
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
            const bool entered = ImGui::InputText("##AIPrompt", aiPromptBuf, sizeof(aiPromptBuf), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (ImGui::Button("Generate Scene") || entered) {
                const std::string prompt = aiPromptBuf;
                if (prompt.rfind("lua:", 0) == 0) {
                    std::string error;
                    log(session.Scripts().ExecuteSnippet(prompt.substr(4), &error) ? "[AI Generator] Ran Lua" : "[AI Generator] " + error);
                } else {
                    log("[AI Generator] " + BGE::SceneCommands::Execute(activeScene, prompt).Summary());
                }
            }
            ImGui::TextWrapped("%s, or 'lua:print(123)'", BGE::SceneCommands::Help());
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
                if (ImGui::Button("Flatten Terrain")) terrainSystem.Reset();
            }
            if (ImGui::CollapsingHeader("Sun & Sky", ImGuiTreeNodeFlags_DefaultOpen)) {
                auto& env = activeScene.Environment();
                ImGui::DragFloat3("Light Direction", &env.LightDirection.x, 0.02f, -1.0f, 1.0f);
                ImGui::ColorEdit3("Sun Color", &env.LightColor.r);
                ImGui::SliderFloat("Sun Intensity", &env.LightIntensity, 0.0f, 5.0f);
                ImGui::ColorEdit3("Ambient Light", &env.AmbientLight.r);
                ImGui::Checkbox("Sun Shadows", &env.CastShadows);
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
            ImGui::Text("Shadow Pass:         %.3f ms", st.ShadowMs);
            ImGui::Text("Sky + Terrain Pass:  %.3f ms", st.SkyTerrainMs);
            ImGui::Text("Multi-Light PBR Pass:%.3f ms", st.PBRPassMs);
            ImGui::Text("Particle Pass:       %.3f ms", st.ParticlePassMs);
            ImGui::Text("HDR Post-FX Pass:    %.3f ms", st.PostFXMs);
            ImGui::Text("NavMesh Walkable Cells: %d", session.NavMesh().GetWalkableCellCount());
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
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f); // follow new output
            }
            ImGui::End();
        }

        BGE::SetupAndRenderAssetGenPanel(assetGenPanel, activeScene, viewportRenderer);
#if defined(BGE_HAS_BRIANS_FURNISHINGS)
        furnishingsPanel.OnImGuiRender(activeScene, viewportRenderer);
#endif

        {
            const auto& st = viewportRenderer.GetStats();
            BGE::FrameProfileStats pStats{};
            pStats.frameTimeMs = dt * 1000.0f;
            pStats.physicsTimeMs = isPlaying ? session.Timings().PhysicsMs : 0.0f;
            pStats.scriptTimeMs = isPlaying ? session.Timings().ScriptMs : 0.0f;
            pStats.shadowPassMs = st.ShadowMs;
            pStats.pbrRenderMs = st.PBRPassMs;
            pStats.postFxMs = st.PostFXMs;
            pStats.drawCalls = st.DrawCalls;
            pStats.triangleCount = st.Triangles;
            pStats.activeEntities = static_cast<uint32_t>(activeScene.Registry().view<BGE::TagComponent>().size());
            pStats.activeParticles = st.ActiveParticles;
            profilerPanel.RecordFrame(pStats);
            profilerPanel.OnImGuiRender();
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
        frameLock.unlock();
        if (options.Frames > 0 && frame + 1 >= options.Frames) {
            saveScreenshot(display_w, display_h);
            for (const auto& line : consoleLogs) std::cout << line << "\n";
            break;
        }
        glfwSwapBuffers(window);
    }

    aiBridge.Stop();
    session.Stop();
    g_spatial_bridge.Stop();
    g_viewport_streamer.Stop();
    g_cinema_sync.Stop();
    BriansEngine::AI::GenerativeGamingBridge::Get().Stop();
    return 0;
}

} // namespace
