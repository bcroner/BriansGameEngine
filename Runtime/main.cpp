// Standalone player: BriansGamePlayer [scene.bge.json] [--frames N] [--screenshot out.png]
#include "Platform/GL.hpp"
#include "Platform/Input.hpp"
#include "AI/CinemaNpcEcsSystem.hpp"
#include "Cinema/CinemaDirectorCamera.hpp"
#include "Cinema/CinemaLiveSync.hpp"
#include "Cinema/ViewportFrameStreamer.hpp"
#include "ECS/Components.hpp"
#include "ECS/Scene.hpp"
#include "Gameplay/CompanionLinks.hpp"
#include "Gameplay/PlaySession.hpp"
#include "Renderer/ViewportRenderer.hpp"
#include "Serialization/SceneSerializer.hpp"
#include <stb_image_write.h>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

namespace {

struct Options {
    std::string Scene = "scene.bge.json";
    std::string Screenshot;
    int Frames = 0; // 0 = run until the window is closed
};

Options ParseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--frames" && i + 1 < argc) o.Frames = std::atoi(argv[++i]);
        else if (a == "--screenshot" && i + 1 < argc) o.Screenshot = argv[++i];
        else o.Scene = a;
    }
    return o;
}

// An entity named MainCamera decides the view.
bool SceneCamera(BGE::Scene& scene, glm::vec3& pos, glm::vec3& target) {
    std::lock_guard lock(scene.Mutex());
    const auto e = scene.FindEntityByName("MainCamera");
    if (e == entt::null) return false;
    const auto& tc = scene.Registry().get<BGE::TransformComponent>(e);
    pos = tc.Position;
    target = pos + glm::vec3(tc.GetRotationMatrix() * glm::vec4(0, 0, -1, 0));
    return true;
}

bool SaveScreenshot(const std::string& path, int w, int h) {
    std::vector<unsigned char> px(static_cast<size_t>(w) * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    stbi_flip_vertically_on_write(1);
    return stbi_write_png(path.c_str(), w, h, 3, px.data(), w * 3) != 0;
}

int Run(GLFWwindow* window, const Options& options) {
    BGE::Scene scene("RuntimeScene");
    BGE::TerrainSystem terrain(64, 40.0f);
    BGE::SceneSerializer serializer(scene, &terrain);
    if (!serializer.DeserializeFromJSON(options.Scene)) {
        std::cerr << "[Player] " << serializer.GetError() << "\n";
        return 1;
    }
    glfwSetWindowTitle(window, scene.GetName().c_str());

    BGE::ViewportRenderer renderer;
    BGE::PlaySession session(scene);
    session.Api().KeyDown = [window](const std::string& k) { return BGE::Platform::IsKeyDown(window, k); };
    session.Api().MouseDown = [window](int b) { return b >= 0 && b <= GLFW_MOUSE_BUTTON_LAST && glfwGetMouseButton(window, b) == GLFW_PRESS; };
    BGE::ConnectGenerativeGaming(session.Api());
    BriansEngine::AI::GenerativeGamingBridge::Get().Start();

    bge::cinema::CinemaLiveSync cinema("127.0.0.1", 8080, 500);
    bge::ai::CinemaNpcController protagonist, antagonist;
    cinema.RegisterNpcController("protagonist", &protagonist);
    cinema.RegisterNpcController("antagonist", &antagonist);
    cinema.Start();
    bge::cinema::CinemaDirectorCamera director;
    bge::cinema::ViewportFrameStreamer streamer("127.0.0.1", 8080, 12);
    streamer.Start();

    session.Start(&terrain);
    double lastTime = glfwGetTime();
    int result = 0;
    for (int frame = 0; !glfwWindowShouldClose(window); ++frame) {
        glfwPollEvents();
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) break;
        const double now = glfwGetTime();
        // Fixed steps make automated runs repeatable.
        const float dt = options.Frames > 0 ? 1.0f / 60.0f : static_cast<float>(now - lastTime);
        lastTime = now;

        int w = 0, h = 0;
        glfwGetFramebufferSize(window, &w, &h);
        const bool live = cinema.HasAsset();
        {
            std::lock_guard lock(scene.Mutex());
            bge::ai::CinemaNpcEcsSystem::Update(scene, protagonist, antagonist, dt, live);
            if (live) {
                const auto asset = cinema.GetLatestAsset();
                bge::ai::CinemaNpcEcsSystem::ApplyWorldConstraints(scene, asset.narrative_matrix.propagated_constraints, dt);
                bge::ai::CinemaNpcEcsSystem::EnforceBigArchTrajectories(scene, asset, dt);
                director.Update(scene, asset, dt);
            }
            glm::vec3 pos, target;
            if (live && director.IsEnabled()) renderer.SetCameraPose(director.GetCameraPosition(), director.GetLookTarget());
            else if (SceneCamera(scene, pos, target)) renderer.SetCameraPose(pos, target);

            session.Update(dt, renderer.GetCameraPosition(), renderer.GetCameraForward());
            session.Particles().Update(scene, dt);
            if (w > 0 && h > 0) {
                renderer.Resize(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
                renderer.Render(scene, dt, true, terrain.HasContent() ? &terrain : nullptr, &session.Particles());
            }
        }

        glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer.GetFramebufferID());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        streamer.CaptureFromActiveFramebuffer(w, h);

        if (options.Frames > 0 && frame + 1 >= options.Frames) {
            if (!options.Screenshot.empty() && !SaveScreenshot(options.Screenshot, w, h)) {
                std::cerr << "[Player] Could not write " << options.Screenshot << "\n";
                result = 1;
            }
            break;
        }
        glfwSwapBuffers(window);
    }

    session.Stop();
    streamer.Stop();
    cinema.Stop();
    BriansEngine::AI::GenerativeGamingBridge::Get().Stop();
    return result;
}

} // namespace

int main(int argc, char** argv) {
    const Options options = ParseArgs(argc, argv);
    // Double-clicking an exported game starts it in the home folder; its files are next to it.
    std::error_code ec;
    if (!fs::exists(options.Scene, ec)) {
        const fs::path dir = fs::absolute(argv[0], ec).parent_path();
        if (fs::exists(dir / options.Scene, ec)) fs::current_path(dir, ec);
    }

    glfwSetErrorCallback([](int, const char* m) { std::cerr << "[Window] " << m << "\n"; });
#ifdef __APPLE__
    glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE);
#endif
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    GLFWwindow* window = glfwCreateWindow(1280, 720, "BriansGameEngine Player", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    if (!BGE::Platform::LoadGL(glfwGetProcAddress)) {
        std::cerr << "[Player] OpenGL 3.3 is required\n";
        glfwTerminate();
        return 1;
    }
    glfwSwapInterval(options.Frames > 0 ? 0 : 1);

    const int result = Run(window, options); // everything that owns GL objects is gone when this returns
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
