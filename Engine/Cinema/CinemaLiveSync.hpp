#pragma once

#include "BriansCinemaAssetLoader.hpp"
#include "../AI/CinemaNpcController.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <sstream>
#include <functional>
#include <mutex>
#include <netdb.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace bge::cinema {


struct CustomWorldAxiom {
    std::string axiom_id = "AX_01";
    std::string premise;
    std::string propagated_rules_csv; // semicolon-separated rules
    bool contradicts_baseline_physics = true;
};

struct DialogueCueEntry {
    int act = 1;
    std::string beat;
    std::string dialogue_cue;
    bool llm_generated = false;
};


struct GccRemoteInput {
    int seq = 0;
    float move_x = 0.0f;
    float move_z = 0.0f;
    std::string action = "NONE";
    std::string target_role = "auto";
};

struct HlsPreviewState {
    std::string manifest_raw;
    int active_segment_count = 0;
    int media_sequence = 0;
    std::vector<DialogueCueEntry> script_cues;
};


class CinemaLiveSync {
public:
    using SceneUpdatedCallback = std::function<void(const CinemaSceneAsset&)>;

    CinemaLiveSync(std::string host = "127.0.0.1", int port = 8080, int poll_interval_ms = 500)
        : host_(std::move(host)), port_(port), poll_interval_ms_(poll_interval_ms) {}

    ~CinemaLiveSync() {
        Stop();
    }

    void RegisterNpcController(const std::string& role, bge::ai::CinemaNpcController* controller) {
        std::lock_guard<std::mutex> lock(mutex_);
        npc_bindings_.emplace_back(role, controller);
        if (has_asset_) {
            controller->BindSceneAsset(latest_asset_, role);
        }
    }

    void SetOnSceneUpdated(SceneUpdatedCallback cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        on_scene_updated_ = std::move(cb);
    }

    void Start() {
        if (running_.exchange(true)) return;
        worker_ = std::thread([this]() { PollLoop(); });
    }

    void Stop() {
        if (!running_.exchange(false)) return;
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    bool PollOnce() {
        std::string gcc_body = HttpGet("/gcc/input");
        if (!gcc_body.empty()) {
            GccRemoteInput parsed_in = ParseGccInput(gcc_body);
            std::lock_guard<std::mutex> lock(mutex_);
            if (parsed_in.seq > gcc_input_.seq) {
                gcc_input_ = std::move(parsed_in);
            }
        }

        std::string body = HttpGet("/scene.json");
        if (body.empty()) return false;

        CinemaSceneAsset parsed = BriansCinemaAssetLoader::ParseFromString(body);
        if (parsed.scene_id.empty()) return false;

        std::string new_sig = parsed.scene_id + ":" + parsed.narrative_matrix.world_logic_hash + ":" +
                              parsed.narrative_matrix.terminal_outcome;

        std::string m3u8_body = HttpGet("/live/stream.m3u8");
        std::string script_body = HttpGet("/live/script.json");
        HlsPreviewState preview = ParseHlsPreview(m3u8_body, script_body);

        SceneUpdatedCallback cb_copy;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            hls_preview_ = std::move(preview);
            if (has_asset_ && new_sig == last_signature_) {
                return false;
            }
            latest_asset_ = parsed;
            last_signature_ = new_sig;
            has_asset_ = true;

            for (auto& [role, ctrl] : npc_bindings_) {
                if (ctrl) {
                    ctrl->BindSceneAsset(latest_asset_, role);
                }
            }
            cb_copy = on_scene_updated_;
        }

        if (cb_copy) {
            cb_copy(parsed);
        }
        return true;
    }

    static std::string EscapeJson(const std::string& raw) {
        std::string out;
        out.reserve(raw.size() + 8);
        for (char c : raw) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += " ";
            else out += c;
        }
        return out;
    }

    bool TriggerRegenerate(
        const std::string& preset,
        const OceanProfile& protag,
        const OceanProfile& antag,
        float illogicality_index,
        const std::string& outcome = "",
        const std::vector<CustomWorldAxiom>& axioms = {}
    ) {
        std::ostringstream json;
        json << "{"
             << "\"scene_id\":\"gcc_editor_live\","
             << "\"preset\":\"" << preset << "\","
             << "\"protagonist_ocean\":\""
             << protag.openness << "," << protag.conscientiousness << ","
             << protag.extraversion << "," << protag.agreeableness << "," << protag.neuroticism << "\","
             << "\"antagonist_ocean\":\""
             << antag.openness << "," << antag.conscientiousness << ","
             << antag.extraversion << "," << antag.agreeableness << "," << antag.neuroticism << "\","
             << "\"lambda\":" << illogicality_index;
        if (!outcome.empty()) {
            json << ",\"outcome\":\"" << EscapeJson(outcome) << "\"";
        }
        json << ",\"axioms\":[";
        for (size_t i = 0; i < axioms.size(); ++i) {
            if (i > 0) json << ",";
            json << "{"
                 << "\"axiom_id\":\"" << EscapeJson(axioms[i].axiom_id) << "\","
                 << "\"premise\":\"" << EscapeJson(axioms[i].premise) << "\","
                 << "\"contradicts_baseline_physics\":" << (axioms[i].contradicts_baseline_physics ? "true" : "false") << ","
                 << "\"propagated_rules\":[";
            std::istringstream rstream(axioms[i].propagated_rules_csv);
            std::string rule;
            bool first_rule = true;
            while (std::getline(rstream, rule, ';')) {
                size_t start = rule.find_first_not_of(" \t");
                if (start == std::string::npos) continue;
                size_t end = rule.find_last_not_of(" \t");
                std::string trimmed = rule.substr(start, end - start + 1);
                if (!first_rule) json << ",";
                json << "\"" << EscapeJson(trimmed) << "\"";
                first_rule = false;
            }
            json << "]}";
        }
        json << "]}";
        std::string resp = HttpPost("/narrative/regenerate", json.str());
        if (resp.empty()) return false;
        return PollOnce();
    }

    GccRemoteInput GetLatestGccInput() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return gcc_input_;
    }

    HlsPreviewState GetHlsPreview() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return hls_preview_;
    }

    CinemaSceneAsset GetLatestAsset() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return latest_asset_;
    }

    bool HasAsset() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return has_asset_;
    }

private:
    void PollLoop() {
        while (running_.load()) {
            try {
                PollOnce();
            } catch (...) {
                // Keep polling resilient if GenerativeCinema server restarts
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(poll_interval_ms_));
        }
    }

    static GccRemoteInput ParseGccInput(const std::string& src) {
        GccRemoteInput out;
        size_t sk = src.find("\"seq\"");
        if (sk != std::string::npos) {
            size_t col = src.find(":", sk);
            if (col != std::string::npos) out.seq = std::atoi(src.c_str() + col + 1);
        }
        size_t mx = src.find("\"move_x\"");
        if (mx != std::string::npos) {
            size_t col = src.find(":", mx);
            if (col != std::string::npos) out.move_x = std::strtof(src.c_str() + col + 1, nullptr);
        }
        size_t mz = src.find("\"move_z\"");
        if (mz != std::string::npos) {
            size_t col = src.find(":", mz);
            if (col != std::string::npos) out.move_z = std::strtof(src.c_str() + col + 1, nullptr);
        }
        out.action = ExtractSimpleString(src, "action");
        out.target_role = ExtractSimpleString(src, "target_role");
        return out;
    }

    static HlsPreviewState ParseHlsPreview(const std::string& m3u8, const std::string& script_json) {
        HlsPreviewState out;
        out.manifest_raw = m3u8;

        std::istringstream lines(m3u8);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.rfind("#EXT-X-MEDIA-SEQUENCE:", 0) == 0) {
                out.media_sequence = std::atoi(line.substr(22).c_str());
            } else if (line.find(".ts") != std::string::npos) {
                ++out.active_segment_count;
            }
        }

        size_t pos = 0;
        while ((pos = script_json.find("{", pos)) != std::string::npos) {
            size_t end = script_json.find("}", pos);
            if (end == std::string::npos) break;
            std::string obj = script_json.substr(pos, end - pos + 1);
            DialogueCueEntry cue;
            size_t act_k = obj.find("\"act\"");
            if (act_k != std::string::npos) {
                size_t col = obj.find(":", act_k);
                if (col != std::string::npos) cue.act = std::atoi(obj.c_str() + col + 1);
            }
            cue.beat = ExtractSimpleString(obj, "beat");
            cue.dialogue_cue = ExtractSimpleString(obj, "dialogue_cue");
            cue.llm_generated = (obj.find("\"llm_generated\": true") != std::string::npos ||
                                 obj.find("\"llm_generated\":true") != std::string::npos);
            if (!cue.dialogue_cue.empty()) {
                out.script_cues.push_back(std::move(cue));
            }
            pos = end + 1;
        }
        return out;
    }

    static std::string ExtractSimpleString(const std::string& src, const std::string& key) {
        std::string tok = "\"" + key + "\"";
        size_t k = src.find(tok);
        if (k == std::string::npos) return "";
        size_t col = src.find(":", k + tok.size());
        if (col == std::string::npos) return "";
        size_t q1 = src.find("\"", col + 1);
        if (q1 == std::string::npos) return "";
        std::string val;
        for (size_t i = q1 + 1; i < src.size(); ++i) {
            if (src[i] == '\\' && i + 1 < src.size()) {
                val += src[i + 1];
                ++i;
            } else if (src[i] == '"') {
                break;
            } else {
                val += src[i];
            }
        }
        return val;
    }

    std::string HttpPost(const std::string& path, const std::string& body) const {
        struct addrinfo hints {};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        struct addrinfo* res = nullptr;
        std::string port_str = std::to_string(port_);
        if (getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res) != 0 || !res) {
            return "";
        }

        int sock = -1;
        for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
            sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (sock < 0) continue;
            if (connect(sock, p->ai_addr, p->ai_addrlen) == 0) break;
            close(sock);
            sock = -1;
        }
        freeaddrinfo(res);
        if (sock < 0) return "";

        std::string req =
            "POST " + path + " HTTP/1.1\r\n"
            "Host: " + host_ + ":" + port_str + "\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: " + std::to_string(body.size()) + "\r\n"
            "Connection: close\r\n\r\n" + body;

        if (send(sock, req.data(), req.size(), 0) < 0) {
            close(sock);
            return "";
        }

        std::string response;
        char buf[4096];
        ssize_t n = 0;
        while ((n = recv(sock, buf, sizeof(buf), 0)) > 0) {
            response.append(buf, static_cast<size_t>(n));
        }
        close(sock);

        size_t header_end = response.find("\r\n\r\n");
        if (header_end == std::string::npos) return "";
        if (response.find("200 OK") == std::string::npos) return "";
        return response.substr(header_end + 4);
    }

    std::string HttpGet(const std::string& path) const {
        struct addrinfo hints {};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        struct addrinfo* res = nullptr;
        std::string port_str = std::to_string(port_);
        if (getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res) != 0 || !res) {
            return "";
        }

        int sock = -1;
        for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
            sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (sock < 0) continue;
            if (connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
                break;
            }
            close(sock);
            sock = -1;
        }
        freeaddrinfo(res);
        if (sock < 0) return "";

        std::string req =
            "GET " + path + " HTTP/1.1\r\n"
            "Host: " + host_ + ":" + port_str + "\r\n"
            "Connection: close\r\n\r\n";

        if (send(sock, req.data(), req.size(), 0) < 0) {
            close(sock);
            return "";
        }

        std::string response;
        char buf[4096];
        ssize_t n = 0;
        while ((n = recv(sock, buf, sizeof(buf), 0)) > 0) {
            response.append(buf, static_cast<size_t>(n));
        }
        close(sock);

        size_t header_end = response.find("\r\n\r\n");
        if (header_end == std::string::npos) return "";
        if (response.find("200 OK") == std::string::npos) return "";
        return response.substr(header_end + 4);
    }

    std::string host_;
    int port_;
    int poll_interval_ms_;

    mutable std::mutex mutex_;
    std::atomic<bool> running_{false};
    std::thread worker_;

    bool has_asset_ = false;
    std::string last_signature_;
    CinemaSceneAsset latest_asset_;
    HlsPreviewState hls_preview_;
    GccRemoteInput gcc_input_;
    std::vector<std::pair<std::string, bge::ai::CinemaNpcController*>> npc_bindings_;
    SceneUpdatedCallback on_scene_updated_;
};

} // namespace bge::cinema
