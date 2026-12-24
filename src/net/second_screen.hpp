#pragma once
// A game's second screen on the phone (docs/SECOND_SCREEN.md). A mod in the game connects on this computer, says how big
// its screen is, and sends pictures; the phone's page shows them and sends the touches back. launchme only carries both:
// it puts nothing into the game. One game at a time (a new one takes the place of the last), any number of phones.
#include "remote_server.hpp"

#include <memory>

namespace second_screen {
inline constexpr uint16_t game_port = 47613;     // Mods know it: 127.0.0.1 only.
inline constexpr uint32_t largest = 2560;        // A side of the screen, in pixels.
inline constexpr const char* protocol = "launchme-second-screen"; // The mod's Upgrade header.

struct Info {
    std::wstring name;       // The game's title, as the mod says it.
    std::string app;         // Its Steam AppID, when the mod gives one.
    uint32_t width = 0, height = 0;
    bool operator==(const Info&) const = default;
};
struct Picture { uint32_t number = 0; std::string bytes; }; // JPEG or PNG.

class Hub : public std::enable_shared_from_this<Hub> {
public:
    ~Hub() { stop(); }
    bool start(uint16_t port = game_port); // false: the port is taken.
    void stop();
    std::optional<Info> game() const;      // Nothing: no mod is connected.
    // The phone's WebSocket: the answer to its request (400 when it is not one).
    remote::Response watch(const remote::Request& request);
    // The two sides over a connection already made; both return when it ends.
    void serveGame(remote::Stream& stream, const std::atomic_bool& stopping);
    void serveViewer(remote::Stream& stream, const std::atomic_bool& stopping);
private:
    void tellGame(std::string_view message);
    void tellViewers();
    std::string viewersMessage() const; // Under mutex_.
    remote::Server server_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Info> info_;
    std::shared_ptr<const Picture> picture_;
    uint32_t turn_ = 0;                    // Which connection is the game's.
    int viewers_ = 0;
    uint16_t view_width_ = 0, view_height_ = 0;
    std::mutex game_mutex_;                // Writing to the game: from its own thread and the phones'.
    remote::Stream* game_ = nullptr;
};

// The messages between the mod and launchme: a letter, the length (4 bytes, the highest first), the content.
std::string pack(char kind, std::string_view content);
}
