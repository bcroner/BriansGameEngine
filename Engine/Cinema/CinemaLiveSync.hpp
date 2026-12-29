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
        std::string body = HttpGet("/scene.json");
        if (body.empty()) return false;

        CinemaSceneAsset parsed = BriansCinemaAssetLoader::ParseFromString(body);
        if (parsed.scene_id.empty()) return false;

        std::string new_sig = parsed.scene_id + ":" + parsed.narrative_matrix.world_logic_hash + ":" +
                              parsed.narrative_matrix.terminal_outcome;

        SceneUpdatedCallback cb_copy;
        {
            std::lock_guard<std::mutex> lock(mutex_);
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

    bool TriggerRegenerate(
        const std::string& preset,
        const OceanProfile& protag,
        const OceanProfile& antag,
        float illogicality_index,
        const std::string& outcome = ""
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
            json << ",\"outcome\":\"" << outcome << "\"";
        }
        json << "}";
        std::string resp = HttpPost("/narrative/regenerate", json.str());
        if (resp.empty()) return false;
        return PollOnce();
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
    std::vector<std::pair<std::string, bge::ai::CinemaNpcController*>> npc_bindings_;
    SceneUpdatedCallback on_scene_updated_;
};

} // namespace bge::cinema
