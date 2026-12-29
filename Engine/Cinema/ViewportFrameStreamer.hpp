#pragma once

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <netdb.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#if defined(__APPLE__)
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

namespace bge::cinema {

class ViewportFrameStreamer {
public:
    ViewportFrameStreamer(std::string host = "127.0.0.1", int port = 8080, int target_fps = 12)
        : host_(std::move(host)), port_(port), frame_interval_ms_(1000 / (target_fps > 0 ? target_fps : 12)) {}

    ~ViewportFrameStreamer() {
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

    void SetEnabled(bool enabled) { enabled_.store(enabled); }
    bool IsEnabled() const { return enabled_.load(); }

    // Call once per frame on the OpenGL render thread right before glfwSwapBuffers
    void CaptureFromActiveFramebuffer(int width, int height) {
        if (!enabled_.load() || !running_.load()) return;
        if (width <= 0 || height <= 0) return;

        auto now = std::chrono::steady_clock::now();
        if (now - last_capture_ < std::chrono::milliseconds(frame_interval_ms_)) {
            return;
        }
        last_capture_ = now;

        size_t byte_count = static_cast<size_t>(width) * static_cast<size_t>(height) * 3;
        std::vector<unsigned char> raw(byte_count);

        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, raw.data());

        std::lock_guard<std::mutex> lock(mutex_);
        pending_raw_ = std::move(raw);
        pending_w_ = width;
        pending_h_ = height;
        has_pending_ = true;
    }

private:
    void SendLoop() {
        while (running_.load()) {
            std::vector<unsigned char> frame_copy;
            int w = 0;
            int h = 0;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (has_pending_) {
                    frame_copy = std::move(pending_raw_);
                    w = pending_w_;
                    h = pending_h_;
                    has_pending_ = false;
                }
            }

            if (!frame_copy.empty() && w > 0 && h > 0) {
                // Flip vertically on worker thread so OpenGL bottom-left origin becomes top-left RGB
                size_t row_bytes = static_cast<size_t>(w) * 3;
                std::vector<unsigned char> flipped(frame_copy.size());
                for (int y = 0; y < h; ++y) {
                    const unsigned char* src_row = frame_copy.data() + static_cast<size_t>(h - 1 - y) * row_bytes;
                    unsigned char* dst_row = flipped.data() + static_cast<size_t>(y) * row_bytes;
                    std::memcpy(dst_row, src_row, row_bytes);
                }
                PostFrame("/stream/frame", flipped, w, h);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    void PostFrame(const std::string& path, const std::vector<unsigned char>& rgb, int w, int h) const {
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

        std::string header =
            "POST " + path + " HTTP/1.1\r\n"
            "Host: " + host_ + ":" + port_str + "\r\n"
            "Content-Type: application/octet-stream\r\n"
            "X-Frame-Width: " + std::to_string(w) + "\r\n"
            "X-Frame-Height: " + std::to_string(h) + "\r\n"
            "Content-Length: " + std::to_string(rgb.size()) + "\r\n"
            "Connection: close\r\n\r\n";

        send(sock, header.data(), header.size(), 0);
        size_t sent_total = 0;
        while (sent_total < rgb.size()) {
            ssize_t n = send(sock, rgb.data() + sent_total, rgb.size() - sent_total, 0);
            if (n <= 0) break;
            sent_total += static_cast<size_t>(n);
        }
        close(sock);
    }

    std::string host_;
    int port_;
    int frame_interval_ms_;

    std::atomic<bool> running_{false};
    std::atomic<bool> enabled_{true};
    std::thread worker_;
    std::chrono::steady_clock::time_point last_capture_{};

    mutable std::mutex mutex_;
    std::vector<unsigned char> pending_raw_;
    int pending_w_ = 0;
    int pending_h_ = 0;
    bool has_pending_ = false;
};

} // namespace bge::cinema
