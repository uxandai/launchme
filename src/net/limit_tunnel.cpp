#include "limit_tunnel.hpp"
#include "download_limit.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/system.hpp"
#include "../platform/unix_descriptors.hpp"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <list>
#include <string_view>
#include <thread>
#include <vector>

namespace {
#ifdef _WIN32
using Socket = SOCKET;
const Socket no_socket = INVALID_SOCKET;
void closeSocket(Socket s) { closesocket(s); }
bool block(Socket s, bool on) { u_long mode = on ? 0 : 1; return ioctlsocket(s, FIONBIO, &mode) == 0; }
bool pending() { return WSAGetLastError() == WSAEWOULDBLOCK; }
using Wait = WSAPOLLFD;
int waitFor(Wait* items, unsigned count) { return WSAPoll(items, count, 100); }
constexpr int flags = 0;
#else
using Socket = int;
constexpr Socket no_socket = -1;
void closeSocket(Socket s) { ::close(s); }
bool block(Socket s, bool on) { const int now = ::fcntl(s, F_GETFL); return now >= 0 && ::fcntl(s, F_SETFL, on ? now & ~O_NONBLOCK : now | O_NONBLOCK) == 0; }
bool pending() { return errno == EINPROGRESS; }
using Wait = pollfd;
int waitFor(Wait* items, unsigned count) { return ::poll(items, count, 100); }
constexpr int flags = unix_descriptors::no_signal;
#endif
constexpr size_t connection_limit = 64;

struct Owned {
    Socket s = no_socket;
    explicit Owned(Socket value = no_socket) : s(value) {}
    ~Owned() { if (s != no_socket) closeSocket(s); }
    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;
};
std::string base64(std::string_view text) {
    constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (size_t i = 0; i < text.size(); i += 3) {
        uint32_t word = 0;
        for (size_t k = 0; k < 3; ++k) word = word << 8 | (i + k < text.size() ? static_cast<unsigned char>(text[i + k]) : 0u);
        for (size_t k = 0; k < 4; ++k) result += i + k > text.size() ? '=' : letters[word >> (18 - 6 * k) & 63];
    }
    return result;
}

class Tunnel final : public LimitTunnel {
    Owned listener_;
    unsigned port_ = 0;
    std::string password_, expected_;
    std::atomic_bool stopping_{false};
    struct Work { std::thread thread; std::atomic_bool done{false}; };
    std::list<Work> connections_; // The accepting thread's.
    std::thread accepting_;

    bool readable(Socket s) const { Wait item{}; item.fd = s; item.events = POLLIN; return waitFor(&item, 1) == 1; }
    bool send(Socket s, std::string_view data) const { // Non-blocking: a side that reads nothing cannot hold the end up.
        while (!data.empty()) {
            if (stopping_) return false;
            Wait item{}; item.fd = s; item.events = POLLOUT;
            const int ready = waitFor(&item, 1);
            if (ready < 0 || (ready && !(item.revents & POLLOUT))) return false;
            if (!ready) continue;
            const auto sent = ::send(s, data.data(), static_cast<int>(data.size()), flags);
            if (sent <= 0) return false;
            data.remove_prefix(static_cast<size_t>(sent));
        }
        return true;
    }
    Socket connectTo(const std::string& host) const {
        addrinfo hints{}, *found = nullptr;
        hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), "443", &hints, &found) != 0) return no_socket;
        Socket result = no_socket;
        for (auto* one = found; one && result == no_socket && !stopping_; one = one->ai_next) {
            Owned next(::socket(one->ai_family, one->ai_socktype, one->ai_protocol));
            if (next.s == no_socket || !block(next.s, false)) continue;
            bool open = ::connect(next.s, one->ai_addr, static_cast<int>(one->ai_addrlen)) == 0;
            if (!open && pending()) for (int i = 0; i < 100 && !stopping_; ++i) { // 10 s an address.
                Wait item{}; item.fd = next.s; item.events = POLLOUT;
                const int ready = waitFor(&item, 1);
                if (!ready) continue;
                int error = 1;
#ifdef _WIN32
                int size = sizeof(error);
                getsockopt(next.s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
#else
                socklen_t size = sizeof(error);
                getsockopt(next.s, SOL_SOCKET, SO_ERROR, &error, &size);
#endif
                open = ready > 0 && !error;
                break;
            }
            if (open) std::swap(result, next.s);
        }
        freeaddrinfo(found);
        return result;
    }
    void serve(Socket accepted) const {
        const Owned client(accepted);
        if (!block(client.s, false)) return;
        // "CONNECT host:443 HTTP/1.1" with the password.
        std::string head;
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (head.find("\r\n\r\n") == head.npos) {
            if (stopping_ || head.size() > 16 * 1024 || std::chrono::steady_clock::now() > end) return;
            if (!readable(client.s)) continue;
            char buffer[4096];
            const auto got = ::recv(client.s, buffer, sizeof(buffer), 0);
            if (got <= 0) return;
            head.append(buffer, static_cast<size_t>(got));
        }
        const auto body = head.find("\r\n\r\n") + 4;
        const auto early = head.substr(body);
        const auto host_end = head.find(":443 HTTP/1.");
        std::string given;
        for (size_t at = head.find("\r\n") + 2; at < body - 2;) {
            const auto next = head.find("\r\n", at);
            const auto line = std::string_view(head).substr(at, next - at);
            constexpr std::string_view name = "proxy-authorization:";
            if (ascii_text::lower(line.substr(0, name.size())) == name) given = std::string(ascii_text::trim(line.substr(name.size()), " \t"));
            at = next + 2;
        }
        if (given != expected_) { send(client.s, "HTTP/1.1 407 Proxy Authentication Required\r\nProxy-Authenticate: Basic\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); return; }
        if (!head.starts_with("CONNECT ") || host_end == head.npos || host_end > head.find("\r\n") || host_end <= 8) {
            send(client.s, "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); return;
        }
        auto host = head.substr(8, host_end - 8);
        if (host.size() > 2 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
        const Owned server(connectTo(host));
        if (server.s == no_socket) { send(client.s, "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); return; }
        if (!send(client.s, "HTTP/1.1 200 Connection established\r\n\r\n") || (!early.empty() && !send(server.s, early))) return;
        std::array<char, 16 * 1024> buffer;
        while (!stopping_) {
            Wait both[2]{};
            both[0].fd = client.s; both[0].events = POLLIN;
            both[1].fd = server.s; both[1].events = POLLIN;
            if (waitFor(both, 2) < 0) return;
            for (int i = 0; i < 2; ++i) if (both[i].revents) {
                const auto got = ::recv(i ? server.s : client.s, buffer.data(), static_cast<int>(buffer.size()), 0);
                if (got <= 0 || !send(i ? client.s : server.s, {buffer.data(), static_cast<size_t>(got)})) return;
                if (i) download_limit::spend(static_cast<uint64_t>(got), [this] { return stopping_.load(); }); // The store waits as we do not read.
            }
        }
    }
    void accept() {
        while (!stopping_) {
            for (auto it = connections_.begin(); it != connections_.end();)
                if (it->done) { it->thread.join(); it = connections_.erase(it); } else ++it;
            if (!readable(listener_.s)) continue;
            const Socket next = ::accept(listener_.s, nullptr, nullptr);
            if (next == no_socket) continue;
            if (connections_.size() >= connection_limit) { closeSocket(next); continue; }
            auto& work = connections_.emplace_back();
            try { work.thread = std::thread([this, next, &work] { serve(next); work.done = true; }); }
            catch (...) { closeSocket(next); connections_.pop_back(); }
        }
        for (auto& work : connections_) work.thread.join();
    }
public:
    bool open() {
        uint8_t bytes[24]{};
        if (!system_info::randomBytes(bytes, sizeof(bytes))) return false;
        for (const auto byte : bytes) { password_ += "0123456789abcdef"[byte >> 4]; password_ += "0123456789abcdef"[byte & 15]; }
        expected_ = "Basic " + base64("launchme:" + password_);
#ifdef _WIN32
        static const bool ready = [] { WSADATA data{}; return WSAStartup(MAKEWORD(2, 2), &data) == 0; }();
        if (!ready) return false;
#endif
        listener_.s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener_.s == no_socket) return false;
#ifndef _WIN32
        ::fcntl(listener_.s, F_SETFD, FD_CLOEXEC);
#endif
        sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::bind(listener_.s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 || ::listen(listener_.s, 32) != 0) return false;
#ifdef _WIN32
        int size = sizeof(address);
#else
        socklen_t size = sizeof(address);
#endif
        if (::getsockname(listener_.s, reinterpret_cast<sockaddr*>(&address), &size) != 0) return false;
        port_ = ntohs(address.sin_port);
        accepting_ = std::thread([this] { accept(); });
        return true;
    }
    ~Tunnel() override { stopping_ = true; if (accepting_.joinable()) accepting_.join(); }
    std::string proxy() const override { return "http://launchme:" + password_ + "@127.0.0.1:" + std::to_string(port_); }
};
}

std::unique_ptr<LimitTunnel> LimitTunnel::start() {
    try {
        auto tunnel = std::make_unique<Tunnel>();
        if (tunnel->open()) return tunnel;
    } catch (...) {}
    return {};
}
std::unique_ptr<LimitTunnel> LimitTunnel::wanted() {
    if (!download_limit::bytes_per_second.load()) return {};
    for (const auto* name : {L"HTTPS_PROXY", L"https_proxy", L"ALL_PROXY", L"all_proxy"}) if (const auto own = system_info::environment(name); own && !own->empty()) return {};
    return start();
}
