#include "AIBridgeServer.hpp"
#include "../ECS/Components.hpp"
#include "../Serialization/GLBAssetLoader.hpp"
#include <nlohmann/json.hpp>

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
            out["entities"].push_back({
                {"name", tag.Tag},
                {"position", {tr.Position.x, tr.Position.y, tr.Position.z}}
            });
        }
        res.set_content(out.dump(2), "application/json");
    });

    m_Server.Post("/api/entity/spawn", [this](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        if (body.is_discarded()) {
            res.status = 400;
            res.set_content("{\"error\":\"Invalid JSON\"}", "application/json");
            return;
        }

        std::string name = body.value("name", "AI_Spawned_Entity");
        entt::entity e = m_Scene.CreateEntity(name);

        {
            std::lock_guard<std::mutex> lock(m_Scene.Mutex());
            if (body.contains("position") && body["position"].size() == 3) {
                auto& tr = m_Scene.Registry().get<TransformComponent>(e);
                tr.Position = {body["position"][0], body["position"][1], body["position"][2]};
            }
            if (body.contains("glb_path")) {
                std::string path = body["glb_path"];
                auto& mc = m_Scene.Registry().emplace<MeshRendererComponent>(e);
                mc.AssetPath = path;
                auto mesh = BGE::GLBAssetLoader::LoadGLTFOrGLB(path);
                mc.Loaded = mesh.Valid;
                mc.VertexCount = static_cast<uint32_t>(mesh.Positions.size() / 3);
                mc.IndexCount = static_cast<uint32_t>(mesh.Indices.size());
            }
        }

        res.set_content(json{{"status", "spawned"}, {"name", name}}.dump(), "application/json");
    });

    m_Server.Post("/api/lua/exec", [this](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        std::string code = body.value("code", "");
        bool ok = m_Scripts.ExecuteSnippet(code);
        res.set_content(json{{"executed", ok}}.dump(), "application/json");
    });
}

AIBridgeServer::~AIBridgeServer() { Stop(); }

void AIBridgeServer::Start() {
    if (m_Running) return;
    m_Running = true;
    m_Thread = std::thread([this]() {
        m_Server.listen("127.0.0.1", m_Port);
    });
}

void AIBridgeServer::Stop() {
    if (!m_Running) return;
    m_Running = false;
    m_Server.stop();
    if (m_Thread.joinable()) m_Thread.join();
}

} // namespace BGE
