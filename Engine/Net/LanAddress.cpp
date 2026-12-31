#include "LanAddress.hpp"

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <arpa/inet.h>
    #include <netinet/in.h>
    #include <sys/socket.h>
    #include <unistd.h>
#endif

namespace BGE::Net {

std::string DetectLanAddress() {
    std::string result = "127.0.0.1";
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return result;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    const bool valid = s != INVALID_SOCKET;
#else
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    const bool valid = s >= 0;
#endif
    if (valid) {
        // Connecting a UDP socket sends nothing; it only asks the OS which interface it would use.
        sockaddr_in remote{};
        remote.sin_family = AF_INET;
        remote.sin_port = htons(9);
        inet_pton(AF_INET, "192.0.2.1", &remote.sin_addr); // reserved documentation address
        sockaddr_in local{};
        socklen_t len = sizeof(local);
        char text[INET_ADDRSTRLEN] = {};
        if (connect(s, reinterpret_cast<sockaddr*>(&remote), sizeof(remote)) == 0 &&
            getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0 &&
            inet_ntop(AF_INET, &local.sin_addr, text, sizeof(text))) result = text;
#ifdef _WIN32
        closesocket(s);
#else
        close(s);
#endif
    }
#ifdef _WIN32
    WSACleanup();
#endif
    return result;
}

} // namespace BGE::Net
