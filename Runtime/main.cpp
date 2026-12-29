#include "../Engine/Cinema/CinemaDirectorCamera.hpp"
#include "../Engine/AI/GenerativeGamingBridge.hpp"
#include "../Engine/Cinema/ViewportFrameStreamer.hpp"
#include "../Engine/AI/CinemaNpcEcsSystem.hpp"
#include "../Engine/Cinema/CinemaLiveSync.hpp"
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#include <GLFW/glfw3.h>
#include <iostream>
#include "ECS/Scene.hpp"
#include "ECS/Components.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/CSharpHost.hpp"
#include "Renderer/ViewportRenderer.hpp"
#include "Physics/PhysicsWorld.hpp"
#include "generative_bridge/BriansEngineNarrativeBridge.hpp"
#include "generative_bridge/BriansCinemaAssetLoader.hpp"
#include "generative_bridge/DdgSceneRuntime.hpp"

int main(int argc, char** argv) {
    BriansEngine::AI::GenerativeGamingBridge::Get().Start("http://127.0.0");


    bge::cinema::CinemaLiveSync g_runtime_cinema_sync("127.0.0.1", 8080, 500);
    bge::ai::CinemaNpcController g_runtime_protag_ai;
    bge::ai::CinemaNpcController g_runtime_antag_ai;
    g_runtime_cinema_sync.RegisterNpcController("protagonist", &g_runtime_protag_ai);
    g_runtime_cinema_sync.RegisterNpcController("antagonist", &g_runtime_antag_ai);
    g_runtime_cinema_sync.Start();
    bge::cinema::CinemaDirectorCamera g_runtime_director_cam;
    bge::cinema::ViewportFrameStreamer g_runtime_streamer("127.0.0.1", 8080, 12);
    g_runtime_streamer.Start();

    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    GLFWwindow* window = glfwCreateWindow(1280, 720, "BriansGameEngine Player", nullptr, nullptr);
    if (!window) { glfwTerminate(); return -1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    BGE::Scene activeScene("RuntimeScene");
    BGE::ScriptEngine scriptEngine(activeScene);
    BGE::CSharpHost csharpHost(activeScene);
    BGE::ViewportRenderer renderer;
    BGE::PhysicsWorld physicsWorld;

    std::string sceneFile = (argc > 1) ? argv[1] : "scene.bge.json";
    BGE::SceneSerializer serializer(activeScene);
    if (serializer.DeserializeFromJSON(sceneFile)) {
        auto view = activeScene.Registry().view<BGE::MeshRendererComponent>();
        for (auto e : view) {
            const auto& mc = view.get<BGE::MeshRendererComponent>(e);
            if (!mc.AssetPath.empty()) {
                auto mesh = BGE::GLBAssetLoader::LoadGLTFOrGLB(mc.AssetPath);
                if (mesh.Valid) renderer.UploadMeshForEntity(static_cast<uint32_t>(e), mesh);
            }
        }
    }

    physicsWorld.OnPlayStart(activeScene);
    double lastTime = glfwGetTime();

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        bge::ai::CinemaNpcEcsSystem::Update(activeScene, g_runtime_protag_ai, g_runtime_antag_ai, 0.016f);
        double now = glfwGetTime();
        float dt = static_cast<float>(now - lastTime);
        lastTime = now;

        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        if (w > 0 && h > 0) renderer.Resize(static_cast<uint32_t>(w), static_cast<uint32_t>(h));

        scriptEngine.Update(dt);
        csharpHost.Update(dt);
        physicsWorld.Step(activeScene, dt);
        renderer.Render(activeScene);

        // Blit FBO to default window framebuffer
        glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer.GetFramebufferID());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        {
            int fb_w = 0, fb_h = 0;
            glfwGetFramebufferSize(window, &fb_w, &fb_h);
            g_runtime_streamer.CaptureFromActiveFramebuffer(fb_w, fb_h);
        }
        glfwSwapBuffers(window);
    }

    physicsWorld.OnPlayStop(activeScene);
    glfwDestroyWindow(window);
    glfwTerminate();
    g_runtime_streamer.Stop();
    g_runtime_cinema_sync.Stop();
        BriansEngine::AI::GenerativeGamingBridge::Get().Stop();
return 0;
}
