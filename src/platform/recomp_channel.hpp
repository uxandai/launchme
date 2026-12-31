#pragma once
// Local NDJSON server channel for Recomp Achievements SPEC v1 (RL_SESSION):
// a Windows named pipe (\\.\pipe\launchme-rl-<session>) or a Unix domain socket on Linux/macOS.
// Runs on its own thread, supports reconnects, and delivers complete JSON lines via callback.
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace recomp_channel {
inline constexpr size_t max_line_bytes = 1u << 20; // 1 MiB per SPEC v1.

class Server {
public:
    using OnLine = std::function<void(std::string_view line)>;

    Server();
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Starts listening with a unique local pipe/socket name; returns false on failure.
    bool start(std::string_view session_id, OnLine on_line);
    // Stops the server thread, closes any active connection and removes the socket file.
    void stop();
    // Queues one JSON object line to be written (appends '\n' if absent). Safe from any thread,
    // including from inside the `on_line` callback.
    void send(std::string line);

    // Value to pass to the child process in the RL_SESSION environment variable.
    const std::wstring& address() const;
    bool running() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace recomp_channel
