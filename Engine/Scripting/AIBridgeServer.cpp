#include "AIBridgeServer.hpp"
#include "../AI/SceneCommands.hpp"
#include "../ECS/Components.hpp"
#include "../Serialization/ComponentJson.hpp"
#include <nlohmann/json.hpp>

using json = nlohmann::json;

namespace BGE {

namespace {

void Reply(httplib::Response& res, const json& body, int status = 200) {
    res.status = status;
    res.set_content(body.dump(2, ' ', false, json::error_handler_t::replace), "application/json");
}

bool ParseBody(const httplib::Request& req, httplib::Response& res, json& out) {
    out = json::parse(req.body, nullptr, false);
    if (out.is_object()) return true;
    Reply(res, {{"error", "Body must be a JSON object"}}, 400);
    return false;
}

std::string Text(const json& j, const char* key, const std::string& fallback = "") {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : fallback;
}

} // namespace

AIBridgeServer::AIBridgeServer(Scene& scene, ScriptEngine& scripts, int port) : m_Scene(scene), m_Scripts(scripts), m_Port(port) {
    m_Server.set_payload_max_length(4 * 1024 * 1024);

    // The server can run Lua, so web pages open in the user's browser must not be able to reach it.
    // The Host check stops DNS rebinding; requiring a JSON content type makes browsers ask for CORS
    // permission first, which is never granted.
    m_Server.set_pre_routing_handler([](const httplib::Request& req, httplib::Response& res) {
        std::string host = req.get_header_value("Host");
        host = host.substr(0, host.rfind(':'));
        const bool local = host == "127.0.0.1" || host == "localhost";
        const bool typed = req.method != "POST" || req.get_header_value("Content-Type").rfind("application/json", 0) == 0;
        if (local && typed) return httplib::Server::HandlerResponse::Unhandled;
        Reply(res, {{"error", local ? "Send Content-Type: application/json" : "Local requests only"}}, local ? 415 : 403);
        return httplib::Server::HandlerResponse::Handled;
    });

    m_Server.Get("/api/scene", [this](const httplib::Request&, httplib::Response& res) {
        std::lock_guard lock(m_Scene.Mutex());
        json out = {{"scene", m_Scene.GetName()}, {"entities", json::array()}};
        auto& reg = m_Scene.Registry();
        for (auto e : reg.view<TagComponent, TransformComponent>()) {
            const auto& tag = reg.get<TagComponent>(e);
            const auto& tr = reg.get<TransformComponent>(e);
            out["entities"].push_back({{"id", static_cast<uint32_t>(e)}, {"name", tag.Tag},
                                       {"position", {tr.Position.x, tr.Position.y, tr.Position.z}},
                                       {"components", EntityToJson(reg, e)}});
        }
        Reply(res, out);
    });

    // Accepts "name" and "position" plus any component from the scene file format.
    m_Server.Post("/api/entity/spawn", [this](const httplib::Request& req, httplib::Response& res) {
        json body;
        if (!ParseBody(req, res, body)) return;
        std::lock_guard lock(m_Scene.Mutex());
        const auto e = m_Scene.CreateEntity(EntityNameFromJson(body, "AI_Spawned_Entity"));
        ApplyEntityJson(m_Scene.Registry(), e, body);
        m_Scene.Registry().get_or_emplace<MeshRendererComponent>(e);
        Reply(res, {{"status", "spawned"}, {"id", static_cast<uint32_t>(e)}, {"name", m_Scene.Registry().get<TagComponent>(e).Tag}});
    });

    m_Server.Post("/api/ai/prompt", [this](const httplib::Request& req, httplib::Response& res) {
        json body;
        if (!ParseBody(req, res, body)) return;
        const std::string prompt = Text(body, "prompt");
        if (prompt.rfind("lua:", 0) == 0) {
            std::string error;
            const bool ok = m_Scripts.ExecuteSnippet(prompt.substr(4), &error);
            Reply(res, {{"status", ok ? "ok" : "error"}, {"reply", ok ? "Executed Lua" : error}}, ok ? 200 : 400);
            return;
        }
        const auto r = SceneCommands::Execute(m_Scene, prompt);
        json out = {{"status", r.Ok() ? "ok" : r.Messages.empty() ? "not_understood" : "partial"}, {"reply", r.Summary()},
                    {"created", r.Created}, {"removed", r.Removed}, {"changed", r.Changed}};
        if (!r.Ok()) out["help"] = SceneCommands::Help();
        Reply(res, out);
    });

    m_Server.Post("/api/lua/exec", [this](const httplib::Request& req, httplib::Response& res) {
        json body;
        if (!ParseBody(req, res, body)) return;
        std::string error;
        const bool ok = m_Scripts.ExecuteSnippet(Text(body, "code"), &error);
        json out = {{"executed", ok}};
        if (!ok) out["error"] = error;
        Reply(res, out);
    });
}

AIBridgeServer::~AIBridgeServer() { Stop(); }

bool AIBridgeServer::Start() {
    if (m_Running) return true;
    // Bind here rather than on the worker so a port that is already in use is reported.
    if (m_Port == 0) m_Port = m_Server.bind_to_any_port("127.0.0.1");
    else if (!m_Server.bind_to_port("127.0.0.1", m_Port)) return false;
    if (m_Port <= 0) return false;
    m_Running = true;
    m_Thread = std::thread([this]() { m_Server.listen_after_bind(); });
    m_Server.wait_until_ready();
    return true;
}

void AIBridgeServer::Stop() {
    if (!m_Running) return;
    m_Running = false;
    m_Server.stop();
    if (m_Thread.joinable()) m_Thread.join();
}

} // namespace BGE
