#pragma once
// Shared by the phone app's server files (phone.cpp, phone_more.cpp).
#include "launcher.hpp"
#include "../net/json.hpp"
#include "../net/remote_server.hpp"
#include "../platform/text_encoding.hpp"

#include <future>

namespace phone {
inline WPARAM remoteKey(std::string_view name, bool desktop) {
    if (name == "menu") return desktop ? VK_APPS : VK_HOME;
    static constexpr std::pair<std::string_view, WPARAM> keys[]{
        {"up", VK_UP}, {"down", VK_DOWN}, {"left", VK_LEFT}, {"right", VK_RIGHT}, {"ok", VK_RETURN}, {"back", VK_ESCAPE}};
    for (const auto& [button, key] : keys) if (name == button) return key;
    return 0;
}
bool hasSecondScreen(const Game& game, const std::shared_ptr<second_screen::Hub>& screen);

struct Context {
    HWND window = nullptr;
    std::shared_ptr<std::atomic_bool> alive;
    std::shared_ptr<launcher_state::PhoneGate> gate;
    std::shared_ptr<launcher_state::PhoneShelf> shelf;
};

inline json::Value text(std::wstring_view value) { return json::string(text_encoding::utf8Lenient(value)); }
inline json::Value flag(bool value) { return json::boolean(value); }
inline json::Value ok(bool done) { auto out = json::object(); out.properties["ok"] = flag(done); return out; }
inline remote::Response reply(int status, const json::Value& value) { return {status, "application/json; charset=utf-8", json::serialize(value)}; }
inline remote::Response refuse(int status) { return {status, "application/json; charset=utf-8", "{}"}; }
inline std::string fieldOf(const json::Value& body, const char* name) { const auto* value = body.get(name); return value ? value->stringOr() : std::string{}; }
const char* imageType(std::span<const uint8_t> bytes); // nullptr: no picture.
inline remote::Response pictureReply(const std::vector<uint8_t>& bytes, const char* cache = "private, max-age=600") {
    const auto* type = imageType(bytes);
    if (!type) return refuse(404);
    return {200, type, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()), cache};
}

// `work` on the UI thread and its result back here; empty: launchme is closing or busy for too long.
template <typename Result>
std::optional<Result> onUi(const Context& context, const std::atomic_bool& stopping, std::function<Result(Launcher&)> work) {
    auto promise = std::make_shared<std::promise<Result>>();
    auto future = promise->get_future();
    auto message = std::make_unique<RemoteMessage>();
    message->run = [promise, work = std::move(work)](Launcher& app) { promise->set_value(work(app)); };
    if (!context.alive->load() || !PostMessageW(context.window, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) return std::nullopt;
    message.release();
    for (int waited = 0; waited < 80 && !stopping && context.alive->load(); ++waited)
        if (future.wait_for(std::chrono::milliseconds(100)) == std::future_status::ready) {
            try { return future.get(); } catch (...) { return std::nullopt; } // Thrown away while closing.
        }
    return std::nullopt;
}

// phone_more.cpp: Glance, screenshots, friends, achievements, the assistant. Asked only after the key (or, for
// /api/picture/…, the ticket) was checked; empty: not one of its paths.
std::optional<remote::Response> more(const Context& context, const remote::Request& request, const json::Value& body, const std::atomic_bool& stopping);
// phone_live_pages.cpp: the server of mods' pages, and the app's questions about them.
remote::Response livePage(const Context& context, const remote::Request& request);
std::optional<remote::Response> live(const Context& context, const remote::Request& request, const json::Value& body, const std::atomic_bool& stopping);
}
// companion_remote.cpp: her picture for ?look=&e=&c=, from the program or the downloaded pack.
remote::Response companionPicture(const remote::Request& request);
