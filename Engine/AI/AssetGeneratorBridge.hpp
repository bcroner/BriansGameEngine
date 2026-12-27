#pragma once
#include <string>
#include <functional>
#include <future>

namespace BGE {

struct AssetGenRequest {
    std::string prompt;
    std::string imagePath;
    std::string outputPath = "Sandbox/GeneratedAssets/generated_asset.glb";
    std::string model = "triposr"; // triposr | instantmesh | trellis | offline
    bool autoRig = false;
    int seed = 42;
};

struct AssetGenResult {
    bool success = false;
    std::string glbPath;
    bool autoRigged = false;
    std::string errorMessage;
};

class AssetGeneratorBridge {
public:
    explicit AssetGeneratorBridge(std::string host = "127.0.0.1", int port = 8420);

    bool IsServerHealthy() const;
    AssetGenResult GenerateSync(const AssetGenRequest& req) const;
    std::future<AssetGenResult> GenerateAsync(const AssetGenRequest& req) const;

private:
    std::string m_Host;
    int m_Port;
    std::string HttpRequest(const std::string& method, const std::string& path, const std::string& body) const;
};

} // namespace BGE
