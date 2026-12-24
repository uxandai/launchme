#include "second_screen.hpp"
#include "json.hpp"
#include "web_socket.hpp"
#include "../artwork/image_codec.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace second_screen {
namespace {
constexpr size_t most = size_t{largest} * largest * 4 + 64;
constexpr float quality = 0.82f;
constexpr uint32_t waiting_pictures = 2; // Sent and not drawn yet: a slow phone skips pictures instead of falling behind.
uint32_t number(std::string_view bytes, size_t at, size_t count) {
    uint32_t out = 0;
    for (size_t i = 0; i < count; ++i) out = out << 8 | static_cast<uint8_t>(bytes[at + i]);
    return out;
}
void put(std::string& out, uint32_t value, int count) { for (int shift = (count - 1) * 8; shift >= 0; shift -= 8) out += static_cast<char>(value >> shift); }

// {"name":"Balatro","app":"2379780","width":1240,"height":1080}
std::optional<Info> hello(std::string_view content) {
    const auto value = json::parse(content, 4096);
    if (!value || value->type != json::Value::Type::object) return std::nullopt;
    const auto field = [&](const char* name) { const auto* found = value->get(name); return found ? *found : json::Value{}; };
    Info out{text_encoding::wideLenient(field("name").stringOr()).substr(0, 120), field("app").stringOr().substr(0, 32), 0, 0};
    const auto width = field("width").intOr(), height = field("height").intOr();
    if (out.name.empty() || width < 16 || height < 16 || width > static_cast<int>(largest) || height > static_cast<int>(largest)) return std::nullopt;
    for (auto& c : out.name) if (c < 32) c = L' ';
    out.width = static_cast<uint32_t>(width); out.height = static_cast<uint32_t>(height);
    return out;
}
// Raw RGBA rows as the game has them, made smaller for the way to the phone.
std::string jpeg(std::string_view rgba, uint32_t width, uint32_t height) {
    image_codec::Image image;
    image.width = width; image.height = height;
    image.pixels.assign(rgba.begin(), rgba.end());
    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) std::swap(image.pixels[i], image.pixels[i + 2]);
    const auto bytes = image_codec::encodeJpeg(image, quality);
    return {bytes.begin(), bytes.end()};
}
}

std::string pack(char kind, std::string_view content) {
    std::string out(1, kind);
    put(out, static_cast<uint32_t>(content.size()), 4);
    out += content;
    return out;
}

bool Hub::start(uint16_t port) {
    const std::weak_ptr<Hub> self = weak_from_this();
    return server_.start(port, [self](const remote::Request& request, const std::atomic_bool&) -> remote::Response {
        // A web page cannot ask for this: a browser always sends an Origin with an upgrade, and only WebSocket's.
        if (request.method != "GET" || request.path != "/second-screen" || !request.header("origin").empty() ||
            ascii_text::lower(request.header("upgrade")) != protocol) return {404, "text/plain", {}};
        remote::Response out{101, {}, {}};
        out.headers = {{"Upgrade", protocol}, {"Connection", "Upgrade"}};
        out.upgrade = [self](remote::Stream& stream, const std::atomic_bool& stopping) { if (const auto hub = self.lock()) hub->serveGame(stream, stopping); };
        return out;
    }, true);
}
void Hub::stop() {
    { std::lock_guard lock(mutex_); ++turn_; }
    server_.stop();
    { std::lock_guard lock(mutex_); info_.reset(); picture_.reset(); }
    changed_.notify_all();
}
std::optional<Info> Hub::game() const { std::lock_guard lock(mutex_); return info_; }

void Hub::tellGame(std::string_view message) {
    std::lock_guard lock(game_mutex_);
    if (game_) game_->send(message);
}
std::string Hub::viewersMessage() const {
    std::string content(1, static_cast<char>(std::min(viewers_, 255)));
    put(content, view_width_, 2); put(content, view_height_, 2);
    return pack('V', content);
}
void Hub::tellViewers() {
    std::string message;
    { std::lock_guard lock(mutex_); message = viewersMessage(); }
    tellGame(message);
}

void Hub::serveGame(remote::Stream& stream, const std::atomic_bool& stopping) {
    uint32_t turn = 0;
    { std::lock_guard lock(mutex_); turn = ++turn_; info_.reset(); picture_.reset(); }
    { std::lock_guard lock(game_mutex_); game_ = nullptr; }
    const auto mine = [&] { std::lock_guard lock(mutex_); return turn == turn_; };
    std::string data;
    std::vector<char> buffer(256 * 1024);
    bool known = false;
    const auto greeting = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (bool good = true; good && !stopping && mine();) {
        const int got = stream.receive(buffer);
        if (got < 0) break;
        data.append(buffer.data(), static_cast<size_t>(got));
        size_t at = 0;
        while (good && data.size() - at >= 5) {
            const char kind = data[at];
            const size_t length = number(data, at + 1, 4);
            if (length > most || (!known && (kind != 'H' || length > 4096))) { good = false; break; }
            if (data.size() - at < 5 + length) { data.reserve(5 + length); break; }
            const auto content = std::string_view(data).substr(at + 5, length);
            at += 5 + length;
            if (kind == 'H') { // Again when the size of its screen changes.
                auto info = hello(content);
                if (!info) { good = false; break; }
                {
                    std::lock_guard lock(mutex_);
                    if (turn != turn_) { good = false; break; }
                    info_ = std::move(info); picture_.reset();
                }
                changed_.notify_all();
                if (!std::exchange(known, true)) { std::lock_guard lock(game_mutex_); game_ = &stream; }
                tellViewers();
                continue;
            }
            if (kind != 'R' && kind != 'J') continue; // From a newer mod.
            bool wanted;
            { std::lock_guard lock(mutex_); wanted = viewers_ > 0; }
            if (!wanted) continue;
            auto picture = std::make_shared<Picture>();
            if (kind == 'J' && length > 4) { picture->number = number(content, 0, 4); picture->bytes = content.substr(4); }
            if (kind == 'R' && length > 8) {
                const auto width = number(content, 4, 2), height = number(content, 6, 2);
                if (!width || !height || width > largest || height > largest || length != 8 + size_t{width} * height * 4) { good = false; break; }
                picture->number = number(content, 0, 4); picture->bytes = jpeg(content.substr(8), width, height);
            }
            if (picture->bytes.empty()) continue;
            { std::lock_guard lock(mutex_); if (turn == turn_) { picture_ = std::move(picture); } }
            changed_.notify_all();
        }
        data.erase(0, at);
        if (!known && std::chrono::steady_clock::now() > greeting) break;
    }
    { std::lock_guard lock(game_mutex_); if (game_ == &stream) game_ = nullptr; }
    { std::lock_guard lock(mutex_); if (turn == turn_) { info_.reset(); picture_.reset(); } }
    changed_.notify_all();
}

remote::Response Hub::watch(const remote::Request& request) {
    const auto accept = web_socket::acceptKey(request.header("sec-websocket-key"));
    if (request.method != "GET" || accept.empty() || ascii_text::lower(request.header("upgrade")) != "websocket" || request.header("sec-websocket-version") != "13") return {400, "text/plain", {}};
    remote::Response out{101, {}, {}};
    out.headers = {{"Upgrade", "websocket"}, {"Connection", "Upgrade"}, {"Sec-WebSocket-Accept", accept}};
    out.upgrade = [hub = shared_from_this()](remote::Stream& stream, const std::atomic_bool& stopping) { hub->serveViewer(stream, stopping); };
    return out;
}

void Hub::serveViewer(remote::Stream& stream, const std::atomic_bool& stopping) {
    { std::lock_guard lock(mutex_); ++viewers_; }
    tellViewers();
    std::mutex writing;
    std::atomic_bool done{false};
    uint32_t unseen = 0; // Under mutex_, as what the writer waits for.
    const auto send = [&](web_socket::Kind kind, std::string_view payload) {
        std::lock_guard lock(writing);
        if (!stream.send(web_socket::frame(kind, payload))) done = true;
    };
    std::thread writer([&] {
        std::optional<Info> told;
        std::shared_ptr<const Picture> drawn;
        for (bool first = true; !done && !stopping;) {
            std::optional<Info> info;
            std::shared_ptr<const Picture> picture;
            {
                std::unique_lock lock(mutex_);
                changed_.wait_for(lock, std::chrono::milliseconds(200), [&] { return done || info_ != told || (picture_ != drawn && picture_ && unseen < waiting_pictures); });
                info = info_;
                if (picture_ != drawn && picture_ && unseen < waiting_pictures) { picture = picture_; ++unseen; }
            }
            if (std::exchange(first, false) || info != told) {
                auto value = json::object();
                value.properties["game"] = json::boolean(info.has_value());
                if (info) {
                    value.properties["name"] = json::string(text_encoding::utf8Lenient(info->name));
                    value.properties["width"] = json::number(info->width); value.properties["height"] = json::number(info->height);
                }
                send(web_socket::Kind::text, json::serialize(value));
                told = std::move(info);
            }
            if (!picture) continue;
            std::string message;
            put(message, picture->number, 4);
            message += picture->bytes;
            send(web_socket::Kind::binary, message);
            drawn = std::move(picture);
        }
    });
    web_socket::Reader reader;
    std::vector<char> buffer(16 * 1024);
    while (!done && !stopping) {
        const int got = stream.receive(buffer);
        if (got < 0) break;
        reader.add({buffer.data(), static_cast<size_t>(got)});
        while (const auto message = reader.next()) {
            if (message->kind == web_socket::Kind::close) { done = true; break; }
            if (message->kind == web_socket::Kind::ping) { send(web_socket::Kind::pong, message->payload); continue; }
            if (message->kind != web_socket::Kind::text) continue;
            // {"seen":true} | {"size":[w,h]} | {"touch":[phase, finger, x, y, picture]}
            const auto value = json::parse(message->payload, web_socket::Reader::most);
            if (!value || value->type != json::Value::Type::object) continue;
            const auto numbers = [&](const char* name, size_t count) {
                std::vector<uint32_t> out;
                const auto* list = value->get(name);
                if (!list || list->type != json::Value::Type::array || list->elements.size() != count) return out;
                for (const auto& one : list->elements) out.push_back(std::isfinite(one.numeric) ? static_cast<uint32_t>(std::clamp(one.numeric, 0.0, 4294967295.0)) : 0u);
                return out;
            };
            if (value->get("seen")) {
                { std::lock_guard lock(mutex_); if (unseen) --unseen; }
                changed_.notify_all();
            } else if (const auto size = numbers("size", 2); !size.empty()) {
                { std::lock_guard lock(mutex_); view_width_ = static_cast<uint16_t>(std::min(size[0], 16384u)); view_height_ = static_cast<uint16_t>(std::min(size[1], 16384u)); }
                tellViewers();
            } else if (const auto touch = numbers("touch", 5); !touch.empty() && touch[0] <= 3 && touch[1] < 10) {
                std::string content{static_cast<char>(touch[0]), static_cast<char>(touch[1])};
                {
                    std::lock_guard lock(mutex_);
                    if (!info_) continue;
                    put(content, std::min(touch[2], info_->width - 1), 2); put(content, std::min(touch[3], info_->height - 1), 2);
                }
                put(content, touch[4], 4);
                tellGame(pack('T', content));
            }
        }
        if (reader.broken()) break;
    }
    done = true;
    changed_.notify_all();
    writer.join();
    { std::lock_guard lock(mutex_); --viewers_; }
    tellViewers();
}
}
