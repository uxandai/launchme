#include "dsx_udp_server.hpp"
#include "../platform/unix_descriptors.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <array>
#include <cstring>

namespace dsx_udp {
namespace {

#ifdef _WIN32
void ensureWinsock() {
    static const bool started = [] {
        WSADATA data{};
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    (void)started;
}
void closeSocket(intptr_t s) {
    if (s != static_cast<intptr_t>(INVALID_SOCKET)) closesocket(static_cast<SOCKET>(s));
}
#else
void closeSocket(intptr_t s) {
    if (s >= 0) close(static_cast<int>(s));
}
#endif

} // namespace

Server::~Server() { stop(); }

bool Server::start(uint16_t port, PacketHandler on_packet, StatusProvider status_provider) {
    stop();
    port_busy_ = false;
    bound_port_ = 0;

#ifdef _WIN32
    ensureWinsock();
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) return false;
#else
    int sock = unix_descriptors::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) return false;
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (bind(sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
        const int err = WSAGetLastError();
        port_busy_ = (err == WSAEADDRINUSE || err == WSAEACCES);
        closesocket(sock);
#else
        port_busy_ = (errno == EADDRINUSE || errno == EACCES);
        close(sock);
#endif
        return false;
    }

    sockaddr_in actual{};
#ifdef _WIN32
    int len = sizeof(actual);
#else
    socklen_t len = sizeof(actual);
#endif
    if (getsockname(sock, reinterpret_cast<sockaddr*>(&actual), &len) == 0)
        bound_port_ = ntohs(actual.sin_port);
    else
        bound_port_ = port;

    socket_ = static_cast<intptr_t>(sock);
    on_packet_ = std::move(on_packet);
    status_provider_ = std::move(status_provider);
    stop_ = false;
    running_ = true;
    worker_ = std::thread([this] { loop(); });
    return true;
}

// The socket is closed only after the worker has left it: its number could belong to another file by then.
void Server::stop() {
    stop_ = true;
    if (worker_.joinable()) {
        // An empty datagram to itself ends the worker's wait at once (100 ms at most without it).
        sockaddr_in self{};
        self.sin_family = AF_INET;
        self.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        self.sin_port = htons(bound_port_);
#ifdef _WIN32
        sendto(static_cast<SOCKET>(socket_), "", 0, 0, reinterpret_cast<const sockaddr*>(&self), sizeof(self));
#else
        sendto(static_cast<int>(socket_), "", 0, 0, reinterpret_cast<const sockaddr*>(&self), sizeof(self));
#endif
        worker_.join();
    }
    closeSocket(socket_);
    socket_ = -1;
    running_ = false;
    bound_port_ = 0;
}

void Server::loop() {
    std::array<char, 8192> buffer{};
    while (!stop_.load()) {
        const intptr_t sock = socket_;
#ifdef _WIN32
        if (sock == -1 || sock == static_cast<intptr_t>(INVALID_SOCKET)) break;
        fd_set read_set{};
        FD_ZERO(&read_set);
        FD_SET(static_cast<SOCKET>(sock), &read_set);
        timeval tv{0, 100000}; // 100 ms poll so stop() is prompt.
        const int ready = select(0, &read_set, nullptr, nullptr, &tv);
        if (ready <= 0) continue;
        sockaddr_in sender{};
        int sender_len = sizeof(sender);
        const int received = recvfrom(static_cast<SOCKET>(sock), buffer.data(), static_cast<int>(buffer.size()), 0,
                                      reinterpret_cast<sockaddr*>(&sender), &sender_len);
        if (received <= 0) continue;
#else
        if (sock < 0) break;
        pollfd pfd{static_cast<int>(sock), POLLIN, 0};
        if (poll(&pfd, 1, 100) <= 0) continue;
        sockaddr_in sender{};
        socklen_t sender_len = sizeof(sender);
        const ssize_t received = recvfrom(static_cast<int>(sock), buffer.data(), buffer.size(), 0,
                                          reinterpret_cast<sockaddr*>(&sender), &sender_len);
        if (received <= 0) continue;
#endif
        const auto packet = dualsense_effects::parseDsxPacket(std::string_view(buffer.data(), static_cast<size_t>(received)));
        if (!packet.valid) continue;
        if (packet.status_requested) {
            const auto status = status_provider_ ? status_provider_() : StatusSnapshot{};
            const auto reply = dualsense_effects::buildDsxStatusReply(status.connected, status.battery_percent, status.device_count);
#ifdef _WIN32
            sendto(static_cast<SOCKET>(sock), reply.data(), static_cast<int>(reply.size()), 0,
                   reinterpret_cast<const sockaddr*>(&sender), sender_len);
#else
            sendto(static_cast<int>(sock), reply.data(), reply.size(), 0,
                   reinterpret_cast<const sockaddr*>(&sender), sender_len);
#endif
        }
        if (!packet.instructions.empty() && on_packet_) on_packet_(packet);
    }
    running_ = false;
}

}
