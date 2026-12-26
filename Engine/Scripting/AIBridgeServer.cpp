#include "AIBridgeServer.hpp"
#include "../ECS/Components.hpp"
#include "../Serialization/GLBAssetLoader.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>

using json = nlohmann::json;

namespace BGE {

AIBridgeServer::AIBridgeServer(Scene& scene, ScriptEngine& scripts, int port)
    : m_Scene(scene), m_Scripts(scripts), m_Port(port) {

    m_Server.Get("/api/scene", [this](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(m_Scene.Mutex());
        json out = {{"scene", m_Scene.GetName()}, {"entities", json::array()}};
        auto view = m_Scene.Registry().view<TagComponent, TransformComponent>();
        for (auto e : view) {
            const auto& tag = view.get<TagComponent>(e);
            const auto& tr = view.get<TransformComponent>(e);
            out["entities"].push_back({{"name", tag.Tag}, {"position", {tr.Position.x, tr.Position.y, tr.Position.z}}});
        }
        res.set_content(out.dump(2), "application/json");
    });

    m_Server.Post("/api/entity/spawn", [this](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        if (body.is_discarded()) { res.status = 400; return; }
        std::string name = body.value("name", "AI_Spawned_Entity");
        entt::entity e = m_Scene.CreateEntity(name);
        {
            std::lock_guard<std::mutex> lock(m_Scene.Mutex());
            if (body.contains("position") && body["position"].size() == 3) {
                m_Scene.Registry().get<TransformComponent>(e).Position = {body["position"][0], body["position"][1], body["position"][2]};
            }
            m_Scene.Registry().emplace<MeshRendererComponent>(e);
        }
        res.set_content(json{{"status", "spawned"}, {"name", name}}.dump(), "application/json");
    });

    m_Server.Post("/api/ai/prompt", [this](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        std::string prompt = body.value("prompt", "");
        std::string low = prompt;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c){ return std::tolower(c); });

        std::string reply = "Executed scene command";
        if (low.find("light") != std::string::npos) {
            for (int i = 0; i < 3; ++i) {
                auto e = m_Scene.CreateEntity("AI_NeonLight_" + std::to_string(i + 1));
                std::lock_guard<std::mutex> lock(m_Scene.Mutex());
                m_Scene.Registry().get<TransformComponent>(e).Position = {-4.0f + i * 4.0f, 2.5f, -1.5f};
                auto& lc = m_Scene.Registry().emplace<LightComponent>(e);
                lc.Color = (i == 0) ? glm::vec3(1.0f, 0.25f, 0.5f) : (i == 1 ? glm::vec3(0.2f, 0.9f, 1.0f) : glm::vec3(1.0f, 0.85f, 0.2f));
                lc.Intensity = 6.5f;
            }
            reply = "Spawned 3 HDR point lights across the scene";
        } else if (low.find("tower") != std::string::npos || low.find("stack") != std::string::npos) {
            for (int i = 0; i < 5; ++i) {
                auto e = m_Scene.CreateEntity("AI_TowerBlock_" + std::to_string(i + 1));
                std::lock_guard<std::mutex> lock(m_Scene.Mutex());
                m_Scene.Registry().get<TransformComponent>(e).Position = {0.0f, 0.6f + i * 1.1f, -2.5f};
                auto& mc = m_Scene.Registry().emplace<MeshRendererComponent>(e);
                mc.BaseColor = {0.95f, 0.65f - i * 0.08f, 0.20f, 1.0f};
                mc.Metallic = 0.85f; mc.Roughness = 0.2f;
                m_Scene.Registry().emplace<RigidBodyComponent>(e);
            }
            reply = "Constructed 5-tier metallic physics tower";
        } else if (low.find("lua:") == 0) {
            bool ok = m_Scripts.ExecuteSnippet(prompt.substr(4));
            reply = ok ? "Executed inline Lua snippet" : "Lua syntax error";
        } else {
            auto e = m_Scene.CreateEntity("AI_Object");
            std::lock_guard<std::mutex> lock(m_Scene.Mutex());
            m_Scene.Registry().get<TransformComponent>(e).Position = {0.0f, 3.0f, 0.0f};
            auto& mc = m_Scene.Registry().emplace<MeshRendererComponent>(e);
            mc.BaseColor = {0.3f, 0.85f, 0.65f, 1.0f};
            m_Scene.Registry().emplace<RigidBodyComponent>(e);
            reply = "Spawned physics-enabled AI_Object";
        }
        res.set_content(json{{"status", "ok"}, {"reply", reply}}.dump(), "application/json");
    });

    m_Server.Post("/api/lua/exec", [this](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        bool ok = m_Scripts.ExecuteSnippet(body.value("code", ""));
        res.set_content(json{{"executed", ok}}.dump(), "application/json");
    });
}

AIBridgeServer::~AIBridgeServer() { Stop(); }
void AIBridgeServer::Start() {
    if (m_Running) return;
    m_Running = true;
    m_Thread = std::thread([this]() { m_Server.listen("127.0.0.1", m_Port); });
}
void AIBridgeServer::Stop() {
    if (!m_Running) return;
    m_Running = false; m_Server.stop();
    if (m_Thread.joinable()) m_Thread.join();
}

} // namespace BGE
