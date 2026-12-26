#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "ImGuizmo.h"
#include <glm/gtc/type_ptr.hpp>
#include <GLFW/glfw3.h>
#include <iostream>
#include <vector>
#include <cstdio>

#include "ECS/Scene.hpp"
#include "ECS/Components.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/CSharpHost.hpp"
#include "Scripting/AIBridgeServer.hpp"

int main() {
    if (!glfwInit()) return -1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    GLFWwindow* window = glfwCreateWindow(1600, 960, "BriansGameEngine IDE (AGPL-3.0)", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return -1;
    }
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
    aiBridge.Start();

    auto cam = activeScene.CreateEntity("Main Camera");
    activeScene.Registry().get<BGE::TransformComponent>(cam).Position = {0.0f, 2.0f, 10.0f};

    auto player = activeScene.CreateEntity("Player_Root");
    activeScene.Registry().emplace<BGE::MeshRendererComponent>(player);

    entt::entity selectedEntity = player;
    ImGuizmo::OPERATION gizmoOp = ImGuizmo::TRANSLATE;
    bool isPlaying = false;
    std::vector<std::string> consoleLogs = {
        "[BGE] Engine Initialized (C++20 / EnTT / Lua 5.4)",
        "[AIBridge] Listening on http://127.0.0.1:8090"
    };

    double lastTime = glfwGetTime();

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = static_cast<float>(now - lastTime);
        lastTime = now;

        if (isPlaying) {
            scriptEngine.Update(dt);
            csharpHost.Update(dt);
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();

        ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());

        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("Save Scene (scene.bge.json)")) {
                    BGE::SceneSerializer serializer(activeScene);
                    if (serializer.SerializeToJSON("scene.bge.json"))
                        consoleLogs.push_back("[Serializer] Saved scene.bge.json");
                }
                if (ImGui::MenuItem("Load Scene (scene.bge.json)")) {
                    BGE::SceneSerializer serializer(activeScene);
                    if (serializer.DeserializeFromJSON("scene.bge.json"))
                        consoleLogs.push_back("[Serializer] Loaded scene.bge.json");
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("GameObject")) {
                if (ImGui::MenuItem("Create Empty Entity")) {
                    selectedEntity = activeScene.CreateEntity("New GameObject");
                    consoleLogs.push_back("[ECS] Created New GameObject");
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::RadioButton("Move (W)", gizmoOp == ImGuizmo::TRANSLATE)) gizmoOp = ImGuizmo::TRANSLATE;
            if (ImGui::RadioButton("Rotate (E)", gizmoOp == ImGuizmo::ROTATE)) gizmoOp = ImGuizmo::ROTATE;
            if (ImGui::RadioButton("Scale (R)", gizmoOp == ImGuizmo::SCALE)) gizmoOp = ImGuizmo::SCALE;
            ImGui::Separator();
            if (ImGui::Button(isPlaying ? "Stop" : "Play")) {
                isPlaying = !isPlaying;
                consoleLogs.push_back(isPlaying ? "[Runtime] Play Mode Started" : "[Runtime] Play Mode Stopped");
            }
            ImGui::EndMainMenuBar();
        }

        ImGui::Begin("Scene Hierarchy");
        {
            std::lock_guard<std::mutex> lock(activeScene.Mutex());
            auto view = activeScene.Registry().view<BGE::TagComponent>();
            for (auto entity : view) {
                const auto& tag = view.get<BGE::TagComponent>(entity).Tag;
                if (ImGui::Selectable(tag.c_str(), selectedEntity == entity)) {
                    selectedEntity = entity;
                }
            }
        }
        ImGui::End();

        ImGui::Begin("Inspector");
        {
            std::lock_guard<std::mutex> lock(activeScene.Mutex());
            auto& reg = activeScene.Registry();
            if (selectedEntity != entt::null && reg.valid(selectedEntity)) {
                auto& tag = reg.get<BGE::TagComponent>(selectedEntity).Tag;
                char buf[256];
                snprintf(buf, sizeof(buf), "%s", tag.c_str());
                if (ImGui::InputText("Name", buf, sizeof(buf))) tag = buf;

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
                    if (ImGui::CollapsingHeader("Mesh Renderer", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char pathBuf[512];
                        snprintf(pathBuf, sizeof(pathBuf), "%s", mc.AssetPath.c_str());
                        if (ImGui::InputText("GLB/glTF Path", pathBuf, sizeof(pathBuf))) {
                            mc.AssetPath = pathBuf;
                        }
                        if (ImGui::Button("Load Mesh")) {
                            auto mesh = BGE::GLBAssetLoader::LoadGLTFOrGLB(mc.AssetPath);
                            mc.Loaded = mesh.Valid;
                            mc.VertexCount = static_cast<uint32_t>(mesh.Positions.size() / 3);
                            mc.IndexCount = static_cast<uint32_t>(mesh.Indices.size());
                            consoleLogs.push_back(mesh.Valid
                                ? "[Asset] Loaded GLB (" + std::to_string(mc.VertexCount) + " verts)"
                                : "[Asset] Failed to load GLB");
                        }
                        ImGui::ColorEdit4("Base Color", &mc.BaseColor.r);
                        ImGui::Text("Status: %s | Verts: %u | Indices: %u",
                            mc.Loaded ? "Loaded" : "Empty", mc.VertexCount, mc.IndexCount);
                    }
                } else if (ImGui::Button("+ Add MeshRenderer")) {
                    reg.emplace<BGE::MeshRendererComponent>(selectedEntity);
                }

                if (reg.all_of<BGE::ScriptComponent>(selectedEntity)) {
                    auto& sc = reg.get<BGE::ScriptComponent>(selectedEntity);
                    if (ImGui::CollapsingHeader("Lua Script", ImGuiTreeNodeFlags_DefaultOpen)) {
                        char scriptBuf[512];
                        snprintf(scriptBuf, sizeof(scriptBuf), "%s", sc.ScriptPath.c_str());
                        if (ImGui::InputText("Script Path", scriptBuf, sizeof(scriptBuf))) {
                            sc.ScriptPath = scriptBuf;
                        }
                        ImGui::Checkbox("Active", &sc.Active);
                    }
                } else if (ImGui::Button("+ Add Lua Script")) {
                    reg.emplace<BGE::ScriptComponent>(selectedEntity);
                }
            }
        }
        ImGui::End();

        ImGui::Begin("3D Viewport");
        ImVec2 vpPos = ImGui::GetCursorScreenPos();
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::Text("Viewport Resolution: %.0fx%.0f | REST API: localhost:8090", avail.x, avail.y);
        ImGui::End();

        ImGui::Begin("Console");
        for (const auto& line : consoleLogs) {
            ImGui::TextUnformatted(line.c_str());
        }
        ImGui::End();

        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.11f, 0.12f, 0.14f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    aiBridge.Stop();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
