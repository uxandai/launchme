// The phone as a game's second screen (src/net/second_screen.hpp): pictures from the mod to the phone, touches back, and
// the WebSocket under it. `--serve <port> <screen.html>` runs both servers for a try with a browser and a made-up game.
#include "../src/net/second_screen.hpp"
#include "../src/net/web_socket.hpp"

#include <chrono>
#include <cstring>
#include <deque>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
using namespace std::chrono_literals;
class Pipe final : public remote::Stream { // One side of a connection, played by the test.
public:
    bool send(std::string_view data) override { std::lock_guard lock(mutex_); out_ += data; changed_.notify_all(); return !closed_; }
    int receive(std::span<char> buffer) override {
        std::unique_lock lock(mutex_);
        changed_.wait_for(lock, 50ms, [&] { return !in_.empty() || closed_; });
        if (in_.empty()) return closed_ ? -1 : 0;
        const auto count = std::min({in_.size(), buffer.size(), size_t{7000}}); // In pieces, as from a network.
        std::copy_n(in_.begin(), count, buffer.begin());
        in_.erase(0, count);
        return static_cast<int>(count);
    }
    void put(std::string_view data) { std::lock_guard lock(mutex_); in_ += data; changed_.notify_all(); }
    void close() { std::lock_guard lock(mutex_); closed_ = true; changed_.notify_all(); }
    bool sees(std::string_view part) { // Within a second.
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 1s, [&] { return out_.find(part) != std::string::npos; });
    }
    size_t count(std::string_view part) {
        std::lock_guard lock(mutex_);
        size_t n = 0;
        for (size_t at = out_.find(part); at != std::string::npos; at = out_.find(part, at + 1)) ++n;
        return n;
    }
    void forget() { std::lock_guard lock(mutex_); out_.clear(); }
private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::string in_, out_;
    bool closed_ = false;
};
std::string masked(std::string_view text, uint8_t first = 0x81) { // As a browser sends it.
    std::string out{static_cast<char>(first), static_cast<char>(0x80 | text.size()), 'k', 'e', 'y', '!'};
    for (size_t i = 0; i < text.size(); ++i) out += static_cast<char>(text[i] ^ "key!"[i % 4]);
    return out;
}

int socketCases() {
    if (web_socket::acceptKey("dGhlIHNhbXBsZSBub25jZQ==") != "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=" || !web_socket::acceptKey("short").empty()) return 1; // RFC 6455, 1.3.
    if (web_socket::frame(web_socket::Kind::text, "Hello") != std::string("\x81\x05Hello") || web_socket::frame(web_socket::Kind::binary, std::string(300, 'x')).substr(0, 4) != std::string("\x82\x7E\x01\x2C", 4)) return 2;
    web_socket::Reader reader;
    const auto whole = masked("one") + masked("fir", 0x01) + masked("", 0x89) + masked("st", 0x80);
    std::string got;
    for (const char c : whole) { reader.add({&c, 1}); while (const auto message = reader.next()) got += std::to_string(static_cast<int>(message->kind)) + message->payload + ";"; }
    if (got != "1one;9;1first;" || reader.broken()) return 3;
    reader.add("\x81\x01x"); // Not masked.
    if (reader.next() || !reader.broken()) return 4;
    return 0;
}

int screenCases() {
    const auto hub = std::make_shared<second_screen::Hub>();
    const std::atomic_bool stopping{false};
    Pipe game, phone;
    std::thread game_side([&] { hub->serveGame(game, stopping); });
    std::thread phone_side([&] { hub->serveViewer(phone, stopping); });
    const auto leave = [&](int result) { game.close(); phone.close(); game_side.join(); phone_side.join(); return result; };
    if (!phone.sees(R"({"game":false})")) return leave(10);
    game.put(second_screen::pack('H', R"({"name":"Balatro","app":"2379780","width":64,"height":48})"));
    if (!phone.sees(R"("name":"Balatro")") || !hub->game() || hub->game()->width != 64) return leave(11);
    if (!game.sees(std::string("V\0\0\0\5\1", 6))) return leave(12); // Somebody looks: pictures are wanted.
    phone.put(masked(R"({"size":[1080,2340]})"));
    if (!game.sees(std::string("V\0\0\0\5\1\x04\x38\x09\x24", 10))) return leave(13);
    // Raw rows become a JPEG; the picture's number goes along.
    std::string raw{0, 0, 0, 9, 0, 64, 0, 48};
    for (int i = 0; i < 64 * 48; ++i) raw += std::string("\xC0\x20\x20\xFF", 4);
    game.put(second_screen::pack('R', raw));
    if (!phone.sees(std::string("\0\0\0\x9\xFF\xD8\xFF", 7))) return leave(14);
    // Two on the way at most, then the newest once one was drawn.
    phone.forget();
    for (char n = 10; n < 20; ++n) { game.put(second_screen::pack('J', std::string{0, 0, 0, n} + "\xFF\xD8picture")); std::this_thread::sleep_for(5ms); }
    if (!phone.sees("picture") || phone.count("picture") != 1) return leave(15);
    phone.put(masked(R"({"seen":true})"));
    if (!phone.sees(std::string("\0\0\0\x13\xFF\xD8picture", 13)) || phone.count("picture") != 2) return leave(16);
    // A touch, held inside the screen, with the picture it was made on.
    phone.put(masked(R"({"touch":[0,1,900,20,19]})"));
    if (!game.sees(std::string("T\0\0\0\x0A\0\1\0\x3F\0\x14\0\0\0\x13", 15))) return leave(17);
    phone.put(masked(R"({"touch":[7,1,9,20,19]})") + masked("broken"));
    // The game goes: the phone is told; another one takes the place.
    Pipe next;
    std::thread next_side([&] { hub->serveGame(next, stopping); });
    phone.forget();
    next.put(second_screen::pack('H', R"({"name":"Other","width":320,"height":240})"));
    const bool other = phone.sees(R"("name":"Other")") && hub->game()->name == L"Other";
    next.close(); next_side.join();
    const bool gone = phone.sees(R"({"game":false})") && !hub->game();
    if (!other || !gone) return leave(18);
    Pipe wrong;
    wrong.put(second_screen::pack('H', R"({"name":"Huge","width":99999,"height":240})"));
    hub->serveGame(wrong, stopping); // Returns by itself.
    if (hub->game()) return leave(19);
    return leave(0);
}

int serve(uint16_t port, const char* page) {
    const auto hub = std::make_shared<second_screen::Hub>();
    remote::Server server;
    std::ifstream in(page, std::ios::binary);
    const std::string html{std::istreambuf_iterator<char>(in), {}};
    if (!hub->start() || !server.start(port, [&](const remote::Request& request, const std::atomic_bool&) {
            return request.path == "/launchme-screen" ? hub->watch(request) : remote::Response{200, "text/html; charset=utf-8", html};
        }, true)) return 1;
    std::cout << "http://127.0.0.1:" << port << "\n" << std::flush;
    std::cin.get();
    server.stop(); hub->stop();
    return 0;
}
}

int main(int count, char** arguments) {
    if (count == 4 && !std::strcmp(arguments[1], "--serve")) return serve(static_cast<uint16_t>(std::atoi(arguments[2])), arguments[3]);
    int result = socketCases();
    if (!result) result = screenCases();
    if (result) std::cerr << "second_screen_tests failed at " << result << '\n';
    return result;
}
