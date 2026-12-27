#include "AssetGeneratorBridge.hpp"
#include <nlohmann/json.hpp>
#include <sstream>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <vector>
#include <thread>
#include <chrono>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
#else
  #include <sys/socket.h>
  #include <arpa/inet.h>
  #include <unistd.h>
#endif

using json = nlohmann::json;

namespace BGE {

AssetGeneratorBridge::AssetGeneratorBridge(std::string host, int port)
    : m_Host(std::move(host)), m_Port(port) {}

std::string AssetGeneratorBridge::HttpRequest(const std::string& method, const std::string& path, const std::string& body) const {
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return "";

    sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(static_cast<uint16_t>(m_Port));
    inet_pton(AF_INET, m_Host.c_str(), &serverAddr.sin_addr);

    if (connect(sock, reinterpret_cast<sockaddr*>(&serverAddr), sizeof(serverAddr)) < 0) {
#ifdef _WIN32
        closesocket(sock);
        WSACleanup();
#else
        close(sock);
#endif
        return "";
    }

    std::ostringstream req;
    req << method << " " << path << " HTTP/1.1\r\n"
        << "Host: " << m_Host << ":" << m_Port << "\r\n"
        << "Content-Type: application/json\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << body;

    std::string rawReq = req.str();
    send(sock, rawReq.c_str(), static_cast<int>(rawReq.size()), 0);

    std::string response;
    char buffer[4096];
    int bytesRead = 0;
    while ((bytesRead = recv(sock, buffer, sizeof(buffer) - 1, 0)) > 0) {
        buffer[bytesRead] = '\0';
        response.append(buffer, bytesRead);
    }

#ifdef _WIN32
    closesocket(sock);
    WSACleanup();
#else
    close(sock);
#endif

    auto headerEnd = response.find("\r\n\r\n");
    if (headerEnd == std::string::npos) return "";
    return response.substr(headerEnd + 4);
}

bool AssetGeneratorBridge::IsServerHealthy() const {
    std::string res = HttpRequest("GET", "/health", "");
    if (res.empty()) return false;
    try {
        auto j = json::parse(res);
        return j.value("status", "") == "ok";
    } catch (...) {
        return false;
    }
}

bool AssetGeneratorBridge::EnsureServerRunning() const {
    if (IsServerHealthy()) return true;

    std::filesystem::path cwd = std::filesystem::current_path();
    std::vector<std::filesystem::path> candidates = {
        cwd / "../BriansAssetGenerator/.venv/bin/bag-server",
        cwd / "../../BriansAssetGenerator/.venv/bin/bag-server",
        cwd / "../BriansAssetGenerator/.venv/Scripts/bag-server.exe",
    };

    std::string launchCmd = "bag-server";
    for (const auto& c : candidates) {
        if (std::filesystem::exists(c)) {
            launchCmd = "\"" + std::filesystem::weakly_canonical(c).string() + "\"";
            break;
        }
    }

#ifdef _WIN32
    std::string cmd = "start /B \"\" " + launchCmd + " > NUL 2>&1";
#else
    std::string cmd = "nohup " + launchCmd + " > /tmp/bag_server.log 2>&1 &";
#endif
    std::system(cmd.c_str());

    for (int i = 0; i < 20; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (IsServerHealthy()) return true;
    }
    return false;
}

AssetGenResult AssetGeneratorBridge::GenerateSync(const AssetGenRequest& req) const {
    AssetGenResult result;
    if (!EnsureServerRunning()) {
        result.errorMessage = "Could not auto-launch bag-server on " + m_Host + ":" + std::to_string(m_Port);
        return result;
    }

    json payload;
    if (!req.prompt.empty()) payload["prompt"] = req.prompt;
    if (!req.imagePath.empty()) payload["image_path"] = req.imagePath;
    payload["output_path"] = req.outputPath;
    payload["model"] = req.model;
    payload["auto_rig"] = req.autoRig;
    payload["rig_type"] = req.rigType;
    payload["seed"] = req.seed;

    std::string rawBody = HttpRequest("POST", "/generate", payload.dump());
    if (rawBody.empty()) {
        result.errorMessage = "Empty response from bag-server on " + m_Host + ":" + std::to_string(m_Port);
        return result;
    }

    try {
        auto j = json::parse(rawBody);
        if (j.value("status", "") == "completed") {
            result.success = true;
            result.glbPath = j.value("glb_path", req.outputPath);
            result.autoRigged = j.value("auto_rigged", false);
        } else {
            result.errorMessage = j.value("detail", "Unknown generation failure");
        }
    } catch (const std::exception& e) {
        result.errorMessage = std::string("JSON parse error: ") + e.what();
    }
    return result;
}

std::future<AssetGenResult> AssetGeneratorBridge::GenerateAsync(const AssetGenRequest& req) const {
    return std::async(std::launch::async, [this, req]() {
        return this->GenerateSync(req);
    });
}

} // namespace BGE
