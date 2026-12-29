#pragma once

#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <glm/glm.hpp>
#include <mutex>
#include <netdb.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace bge::cinema {

struct SpatialActorTelemetry {
    float pan_x = 0.0f;   // -1.0 (left) -> +1.0 (right)
    float depth_z = 0.8f; // +1.0 (front) -> -1.0 (rear)
    float elev_y = 0.1f;  //  0.0 (ear) -> +1.0 (height speakers TFL/TFR)
};

class SpatialAudioBridge {
public:
    SpatialAudioBridge(std::string host = "127.0.0.1", int port = 8080, int update_hz = 10)
        : host_(std::move(host)), port_(port), interval_ms_(1000 / (update_hz > 0 ? update_hz : 10)) {}

    ~SpatialAudioBridge() {
        Stop();
    }

    void Start() {
        if (running_.exchange(true)) return;
        worker_ = std::thread([this]() { SendLoop(); });
    }

    void Stop() {
        if (!running_.exchange(false)) return;
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    void UpdateFromScene(
        BGE::Scene& scene,
        const glm::vec3& cam_pos,
        const glm::vec3& cam_forward
    ) {
        if (!running_.load()) return;
        auto now = std::chrono::steady_clock::now();
        if (now - last_sample_ < std::chrono::milliseconds(interval_ms_)) return;
        last_sample_ = now;

        glm::vec3 fwd = (glm::length(cam_forward) > 0.001f) ? glm::normalize(cam_forward) : glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 world_up(0.0f, 1.0f, 0.0f);
        glm::vec3 right = glm::normalize(glm::cross(fwd, world_up));
        glm::vec3 up = glm::normalize(glm::cross(right, fwd));

        SpatialActorTelemetry protag_tel{0.0f, 0.8f, 0.1f};
        SpatialActorTelemetry antag_tel{0.0f, 0.8f, 0.1f};

        auto& reg = scene.Registry();
        auto view = reg.view<BGE::TagComponent, BGE::TransformComponent>();
        for (auto [entity, tag_comp, tx] : view.each()) {
            if (!(tx.Scale.x > 0.01f)) continue;

            std::string role = "";
            if (tag_comp.Tag == "Protagonist" || tag_comp.Tag == "PlayerHero") role = "protagonist";
            else if (tag_comp.Tag == "Antagonist" || tag_comp.Tag == "SeekerDrone") role = "antagonist";

            if (reg.all_of<BGE::CinemaCharacterComponent>(entity)) {
                role = reg.get<BGE::CinemaCharacterComponent>(entity).Role;
            }
            if (role != "protagonist" && role != "antagonist") continue;

            glm::vec3 to_actor = tx.Position - cam_pos;
            float dist = glm::length(to_actor);
            glm::vec3 dir = (dist > 0.001f) ? (to_actor / dist) : fwd;

            SpatialActorTelemetry tel;
            tel.pan_x = std::clamp(glm::dot(dir, right), -1.0f, 1.0f);
            tel.depth_z = std::clamp(glm::dot(dir, fwd), -1.0f, 1.0f);
            tel.elev_y = std::clamp(glm::dot(dir, up) * 1.5f, 0.0f, 1.0f);

            if (role == "protagonist") protag_tel = tel;
            else antag_tel = tel;
        }

        std::ostringstream json;
        json << "{\"actors\":{"
             << "\"protagonist\":{\"pan_x\":" << protag_tel.pan_x << ",\"depth_z\":" << protag_tel.depth_z << ",\"elev_y\":" << protag_tel.elev_y << "},"
             << "\"antagonist\":{\"pan_x\":" << antag_tel.pan_x << ",\"depth_z\":" << antag_tel.depth_z << ",\"elev_y\":" << antag_tel.elev_y << "}"
             << "}}";

        std::lock_guard<std::mutex> lock(mutex_);
        pending_json_ = json.str();
    }

private:
    void SendLoop() {
        while (running_.load()) {
            std::string payload;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!pending_json_.empty()) {
                    payload = std::move(pending_json_);
                    pending_json_.clear();
                }
            }
            if (!payload.empty()) {
                PostJson("/stream/spatial", payload);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }

    void PostJson(const std::string& path, const std::string& body) const {
        struct addrinfo hints {};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        struct addrinfo* res = nullptr;
        std::string port_str = std::to_string(port_);
        if (getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res) != 0 || !res) {
            return;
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
        if (sock < 0) return;

        std::string req =
            "POST " + path + " HTTP/1.1\r\n"
            "Host: " + host_ + ":" + port_str + "\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: " + std::to_string(body.size()) + "\r\n"
            "Connection: close\r\n\r\n" + body;

        send(sock, req.data(), req.size(), 0);
        close(sock);
    }

    std::string host_;
    int port_;
    int interval_ms_;
    std::atomic<bool> running_{false};
    std::thread worker_;
    std::chrono::steady_clock::time_point last_sample_{};
    mutable std::mutex mutex_;
    std::string pending_json_;
};

} // namespace bge::cinema
