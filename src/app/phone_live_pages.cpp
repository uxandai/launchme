// Pages of games' mods for the phone (src/net/phone_live.hpp): which of them answer now, and the server that passes one
// on. A page is somebody else's program: it gets an address (port) of its own, never sees the app's key, and is let
// through only for the phone that opened it.
#include "phone_internal.hpp"
#include "../library/search.hpp"
#include "../net/http.hpp"
#include "../net/second_screen.hpp"
#include "../platform/embedded_resources.hpp"
#include "../platform/unix_time.hpp"

using namespace phone;
namespace {
constexpr const char* open_path = "/launchme-open";
constexpr size_t most_page = 24 * 1024 * 1024;
constexpr const char* screen_policy = "default-src 'none'; img-src blob:; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self' ws:; "
                                      "base-uri 'none'; form-action 'none'; frame-ancestors 'none'";
constexpr int screen_resource = 65003; // res/phone/screen.html.
std::shared_ptr<second_screen::Hub> screenOf(const phone::Context& context) { std::lock_guard lock(context.shelf->mutex); return context.shelf->screen; }
struct Found { std::wstring name; uint16_t port = 0; std::string path; };
std::wstring address(uint16_t port, std::string_view target) { return L"http://127.0.0.1:" + std::to_wstring(port) + text_encoding::wideLenient(target); }
}

bool phone::hasSecondScreen(const Game& game, const std::shared_ptr<second_screen::Hub>& screen) {
    const auto playing = screen ? screen->game() : std::nullopt;
    return playing && ((game.source == GameSource::steam && playing->app == std::to_string(game.app_id)) ||
                       foldGameTitle(playing->name) == foldGameTitle(game.name));
}

std::optional<remote::Response> phone::live(const Context& context, const remote::Request& request, const json::Value& body, const std::atomic_bool& stopping) {
    const bool post = request.method == "POST";
    const auto id = post ? fieldOf(body, "id") : request.param("id");
    struct Ask { std::vector<Found> pages; int port = 0; };
    const auto ask = onUi<std::optional<Ask>>(context, stopping, [id, screen = screenOf(context)](Launcher& app) -> std::optional<Ask> {
        const auto game = app.phoneGame(id);
        const int port = app.phoneLivePort();
        if (!game || !port) return std::nullopt;
        Ask out{{}, port};
        if (hasSecondScreen(*game, screen))
            out.pages.push_back({{}, second_screen::game_port, "/"});
        for (const auto* page : phone_live::pagesOf(foldGameTitle(game->name))) out.pages.push_back({page->name, page->port, page->path});
        if (const int own = app.settingsForPhone().phone_live_port) out.pages.push_back({{}, static_cast<uint16_t>(own), "/"});
        return out;
    });
    if (!ask || !*ask) return refuse(404);
    const auto& pages = (*ask)->pages;
    if (post) {
        const auto wanted = fieldOf(body, "port");
        for (const auto& page : pages) {
            if (std::to_string(page.port) != wanted) continue;
            std::lock_guard lock(context.shelf->mutex);
            const auto ticket = context.shelf->live.ticket(page.port, page.path, static_cast<int64_t>(unix_time::now()));
            if (ticket.empty()) return refuse(503);
            auto out = ok(true);
            out.properties["port"] = json::number((*ask)->port); out.properties["path"] = json::string(std::string(open_path) + "?t=" + ticket);
            return reply(200, out);
        }
        return refuse(404);
    }
    auto out = json::object();
    auto list = json::array();
    for (const auto& page : pages) {
        const bool second = page.port == second_screen::game_port;
        if (stopping || (!second && !httpLocal(address(page.port, page.path), L"", nullptr, most_page, 900).status)) continue; // Nobody there: the mod or the game is not running.
        auto one = json::object();
        one.properties["name"] = text(page.name); one.properties["port"] = json::string(std::to_string(page.port));
        one.properties["screen"] = flag(second);
        list.elements.push_back(std::move(one));
    }
    out.properties["pages"] = std::move(list);
    return reply(200, out);
}

remote::Response phone::livePage(const Context& context, const remote::Request& request) {
    const bool get = request.method == "GET" || request.method == "HEAD", post = request.method == "POST";
    if (!get && !post) return refuse(405);
    const auto now = static_cast<int64_t>(unix_time::now());
    {
        std::lock_guard lock(context.gate->mutex);
        if (!phone_access::hostAllowed(request.header("host"), static_cast<uint16_t>(context.gate->port + 1), context.gate->names) ||
            !phone_access::originAllowed(request.header("origin"), request.header("host"), post)) return refuse(403);
    }
    if (get && request.path == open_path) {
        std::lock_guard lock(context.shelf->mutex);
        const auto opened = context.shelf->live.open(request.param("t"), now);
        if (!opened) return refuse(401);
        remote::Response out{302, "text/plain", {}};
        out.headers.emplace_back("Location", opened->path);
        out.headers.emplace_back("Set-Cookie", std::string(phone_live::cookie_name) + "=" + opened->session + "; Path=/; HttpOnly; SameSite=Lax");
        return out;
    }
    std::optional<uint16_t> port;
    { std::lock_guard lock(context.shelf->mutex); port = context.shelf->live.port(phone_live::cookieOf(request.header("cookie"), phone_live::cookie_name), now); }
    if (!port) return refuse(401);
    if (*port == second_screen::game_port) { // Ours: the page and its WebSocket.
        if (request.path == "/launchme-screen") {
            const auto screen = screenOf(context);
            return !screen ? refuse(503) : !phone_access::originAllowed(request.header("origin"), request.header("host"), true) ? refuse(403) : screen->watch(request);
        }
        const auto page = embedded_resources::find(screen_resource);
        if (!get || request.path != "/" || !page || page->empty()) return refuse(404);
        remote::Response out{200, "text/html; charset=utf-8", std::string(reinterpret_cast<const char*>(page->data()), page->size())};
        out.headers.emplace_back("Content-Security-Policy", screen_policy);
        return out;
    }
    std::wstring headers;
    if (const auto type = request.header("content-type"); post && !type.empty()) headers = L"Content-Type: " + text_encoding::wideLenient(type) + L"\r\n";
    const auto page = httpLocal(address(*port, request.target), headers, post ? &request.body : nullptr, most_page, 15000);
    if (!page.status) return refuse(503);
    auto type = text_encoding::utf8Lenient(page.content_type);
    std::erase_if(type, [](char c) { return c == '\r' || c == '\n'; });
    return {static_cast<int>(page.status), type.empty() ? "application/octet-stream" : type, std::string(page.body.begin(), page.body.end())};
}

int Launcher::phoneLivePort() const { return phoneAllowed() && phone_.live && phone_.live->running() ? phone_.live->port() : 0; }
