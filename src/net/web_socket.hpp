#pragma once
// WebSocket (RFC 6455) for a page launchme serves itself (src/net/second_screen.cpp): the server's side only, over a
// connection remote::Server hands on. No extensions, no compression.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace web_socket {
std::string acceptKey(std::string_view key); // Sec-WebSocket-Accept; empty for a key that is not one.

enum class Kind : uint8_t { text = 1, binary = 2, close = 8, ping = 9, pong = 10 };
std::string frame(Kind kind, std::string_view payload); // One whole message, unmasked as a server sends it.

// What the browser sends, put together from the pieces as they come.
class Reader {
public:
    static constexpr size_t most = 64 * 1024;
    struct Message { Kind kind; std::string payload; };
    void add(std::string_view bytes) { data_ += bytes; }
    std::optional<Message> next(); // Nothing: more is needed, or broken().
    bool broken() const { return broken_; } // Not masked, too long or not WebSocket: hang up.
private:
    std::string data_, joined_;
    uint8_t joining_ = 0;
    bool broken_ = false;
};
}
