// The speed limit and the tunnel it uses for the stores' programs: what it refuses, and that it keeps the pace.
#include "../src/net/download_limit.hpp"
#include "../src/net/limit_tunnel.hpp"
#include <iostream>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define closesocket ::close
#endif
#define CHECK(condition) do { if (!(condition)) { std::cerr << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

namespace {
std::string ask(int port, const std::string& text) {
    const auto s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{}; to.sin_family = AF_INET; to.sin_addr.s_addr = htonl(INADDR_LOOPBACK); to.sin_port = htons(static_cast<uint16_t>(port));
    std::string answer;
    if (::connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == 0 && ::send(s, text.data(), static_cast<int>(text.size()), 0) > 0) {
        char buffer[512];
        for (int got; (got = static_cast<int>(::recv(s, buffer, sizeof(buffer), 0))) > 0;) answer.append(buffer, static_cast<size_t>(got));
    }
    closesocket(s);
    return answer;
}
}

int main() {
    using Clock = std::chrono::steady_clock;
    const auto took = [](const auto& work) { const auto start = Clock::now(); work(); return std::chrono::duration<double>(Clock::now() - start).count(); };
    CHECK(!LimitTunnel::wanted()); // No limit, no tunnel.
    CHECK(took([] { download_limit::spend(1ull << 40); }) < 0.1);
    download_limit::bytes_per_second = 1000000;
    // Two downloads share the one allowance.
    const auto both = took([] {
        std::thread other([] { for (int i = 0; i < 10; ++i) download_limit::spend(40000); });
        for (int i = 0; i < 10; ++i) download_limit::spend(40000);
        other.join();
    });
    CHECK(both > 0.45 && both < 2.5);
    CHECK(took([] { download_limit::spend(100000000, [] { return true; }); }) < 0.2); // Cancelled.
    download_limit::bytes_per_second = 0;

    auto tunnel = LimitTunnel::start();
    CHECK(tunnel);
    const auto address = tunnel->proxy();
    CHECK(address.starts_with("http://launchme:") && address.find("@127.0.0.1:") != address.npos);
    const int port = std::stoi(address.substr(address.rfind(':') + 1));
    CHECK(ask(port, "CONNECT example.com:443 HTTP/1.1\r\n\r\n").starts_with("HTTP/1.1 407"));
    CHECK(ask(port, "CONNECT example.com:443 HTTP/1.1\r\nProxy-Authorization: Basic bGF1bmNobWU6eA==\r\n\r\n").starts_with("HTTP/1.1 407"));
    CHECK(took([&] { tunnel.reset(); }) < 2);
    CHECK(ask(port, "x\r\n\r\n").empty());
    std::cout << "limit tunnel ok\n";
    return 0;
}
