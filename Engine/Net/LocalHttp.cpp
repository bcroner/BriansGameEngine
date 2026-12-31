#include "LocalHttp.hpp"
#include <httplib.h>

namespace BGE::Net {

namespace {
void Configure(httplib::Client& cli, int timeoutMs) {
    const auto timeout = std::chrono::milliseconds(timeoutMs);
    cli.set_connection_timeout(timeout);
    cli.set_read_timeout(timeout);
    cli.set_write_timeout(timeout);
}
} // namespace

HttpResult Get(const std::string& host, int port, const std::string& path, int timeoutMs) {
    httplib::Client cli(host, port);
    Configure(cli, timeoutMs);
    auto res = cli.Get(path);
    return res ? HttpResult{res->status, res->body} : HttpResult{};
}

HttpResult Post(const std::string& host, int port, const std::string& path, const std::string& body,
                const std::string& contentType, int timeoutMs, const std::map<std::string, std::string>& headers) {
    httplib::Client cli(host, port);
    Configure(cli, timeoutMs);
    httplib::Headers h(headers.begin(), headers.end());
    auto res = cli.Post(path, h, body, contentType);
    return res ? HttpResult{res->status, res->body} : HttpResult{};
}

} // namespace BGE::Net
