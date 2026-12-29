#pragma once
// "Playing …" on the player's Discord profile (Rich Presence): the Discord program on this computer is told over
// its local socket (discord-ipc-0..9). No account, no token, nothing over the network from here. The web client
// inside Launchme has no such socket. What may be shown is decided by the caller (src/app/web_panel.cpp).
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace discord_presence {
// Launchme's application in Discord's Developer Portal (a public number, no secret). Empty: not registered yet,
// and the setting is not offered.
inline constexpr std::string_view application_id = "";

struct Activity {
    std::string game;    // UTF-8.
    int64_t started = 0; // Unix seconds.
    bool operator==(const Activity&) const = default;
};

enum class Op : uint32_t { handshake = 0, frame = 1, close = 2, ping = 3, pong = 4 };
struct Packet { Op op = Op::frame; std::string body; };
inline constexpr uint32_t max_body = 64 * 1024;
std::string pack(Op op, std::string_view body); // Two little-endian 32-bit numbers (kind, length), then the JSON.
std::string handshake(std::string_view application);
std::string activityCommand(const Activity& activity, uint32_t process, uint64_t nonce);

// One connection to Discord's program. Reads and writes give up after a moment.
class Channel {
public:
    virtual ~Channel() = default;
    virtual bool write(std::string_view bytes) = 0;
    virtual std::optional<Packet> read(std::chrono::milliseconds wait) = 0;
};
using Open = std::function<std::unique_ptr<Channel>()>;
std::unique_ptr<Channel> openLocal(); // Null: no Discord program is running.

struct Pace { std::chrono::milliseconds retry{20000}, between{4000}, answer{2000}; };

// Keeps the profile at what was shown last, from its own thread. Ending the connection takes the activity away.
class Presence {
public:
    using Pace = discord_presence::Pace; // Declared outside: GCC takes no `{}` default for a struct of the class itself.
    explicit Presence(std::string application, Open open = openLocal, Pace pace = {});
    ~Presence();
    Presence(const Presence&) = delete;
    Presence& operator=(const Presence&) = delete;
    void show(std::optional<Activity> activity); // Nothing: the profile is cleared.
private:
    void run();
    bool connect(std::unique_ptr<Channel>& channel) const;
    const std::string application_;
    const Open open_;
    const Pace pace_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Activity> wanted_;
    bool stop_ = false;
    std::thread thread_;
};
} // namespace discord_presence
