#pragma once
// Small blocking HTTP helpers for the companion servers (GenerativeCinema, GenerativeGaming,
// BriansAssetGenerator). Built on cpp-httplib so behaviour is the same on every platform.
#include <map>
#include <string>

namespace BGE::Net {

struct HttpResult {
    int Status = 0;          // 0 means the server could not be reached
    std::string Body;
    bool Ok() const { return Status >= 200 && Status < 300; }
};

HttpResult Get(const std::string& host, int port, const std::string& path, int timeoutMs = 1000);
HttpResult Post(const std::string& host, int port, const std::string& path, const std::string& body,
                const std::string& contentType = "application/json", int timeoutMs = 1000,
                const std::map<std::string, std::string>& headers = {});

} // namespace BGE::Net
