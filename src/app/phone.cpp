// launchme on the phone (docs/PHONE.md): the page in res/phone and what it asks for. The server's threads check who
// is asking (src/net/phone_access.hpp) and hand the work to the UI thread; only pictures are read where they are.
// Nothing here goes round the profile: what the phone may see or start is what the person at the screen may.
#include "phone_internal.hpp"
#include "launcher_internal.hpp"
#include "qrcodegen.hpp"
#include "../artwork/cover_cache.hpp"
#include "../artwork/image_codec.hpp"
#include "../library/search.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/diagnostics.hpp"
#include "../platform/embedded_resources.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"
#include "../ui/desktop_view.hpp"

#include <algorithm>
#include <array>

using namespace settings_ui;
using namespace phone;
using text_encoding::utf8Lenient;
using text_encoding::wideLenient;
const char* phone::imageType(std::span<const uint8_t> bytes) {
    const std::string_view head(reinterpret_cast<const char*>(bytes.data()), std::min<size_t>(bytes.size(), 12));
    return head.starts_with("\x89PNG") ? "image/png" : head.starts_with("\xFF\xD8") ? "image/jpeg" : head.starts_with("GIF8") ? "image/gif" : head.starts_with("BM") ? "image/bmp" :
           head.size() == 12 && head.substr(8, 4) == "WEBP" ? "image/webp" : nullptr;
}

namespace {
constexpr int icon_resource = 65002;
constexpr int page_resource = 65001; // res/phone/index.html (CMakeLists.txt, companion.rc).
constexpr size_t recent_most = 12, library_most = 600;
constexpr const char* page_policy = "default-src 'none'; img-src 'self'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'; "
                                    "manifest-src 'self'; worker-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";

std::wstring hours(uint64_t minutes) {
    if (minutes < 60) return minutes ? std::to_wstring(minutes) + L" min" : std::wstring{};
    return std::to_wstring(minutes / 60) + tr(L" godz.");
}
const char* languageCode() {
    switch (i18n::language()) {
    case i18n::Language::pl: return "pl";
    case i18n::Language::pt_br: return "pt";
    case i18n::Language::es: return "es";
    case i18n::Language::de: return "de";
    case i18n::Language::fr: return "fr";
    default: return "en";
    }
}

remote::Response serve(const Context& context, const remote::Request& request, const std::atomic_bool& stopping) {
    const auto& path = request.path;
    const bool get = request.method == "GET" || request.method == "HEAD", post = request.method == "POST";
    if (!get && !post) return refuse(405);
    const auto now = static_cast<int64_t>(unix_time::now());
    auto& gate = *context.gate;
    {
        std::lock_guard lock(gate.mutex);
        if (!phone_access::hostAllowed(request.header("host"), gate.port, gate.names) ||
            !phone_access::originAllowed(request.header("origin"), request.header("host"), post)) return refuse(403);
    }
    // The page itself says nothing about anyone.
    if (get && (path == "/" || path == "/index.html")) {
        const auto page = embedded_resources::find(page_resource);
        if (!page || page->empty()) return refuse(404);
        remote::Response out{200, "text/html; charset=utf-8", std::string(reinterpret_cast<const char*>(page->data()), page->size())};
        out.headers.emplace_back("Content-Security-Policy", page_policy);
        return out;
    }
    if (get && path == "/manifest.webmanifest")
        return {200, "application/manifest+json", R"({"name":"launchme","short_name":"launchme","start_url":"/","display":"standalone","background_color":"#0f1115","theme_color":"#0f1115","icons":[{"src":"/icon-192.png","sizes":"192x192","type":"image/png"},{"src":"/icon.png","sizes":"512x512","type":"image/png"}]})"};
    if (get && (path == "/icon.png" || path == "/icon-192.png")) {
        const auto icon = embedded_resources::find(icon_resource);
        if (!icon || icon->empty()) return refuse(404);
        if (path == "/icon-192.png") {
            static const auto icon192 = [icon] {
                const auto image = image_codec::decode(*icon, [](const auto&) { return image_codec::Size{192, 192}; });
                return image ? image_codec::encodePng(*image) : std::vector<uint8_t>{};
            }();
            return pictureReply(icon192, "max-age=86400");
        }
        return {200, "image/png", std::string(reinterpret_cast<const char*>(icon->data()), icon->size()), "max-age=86400"};
    }
    if (get && path == "/sw.js") return {200, "text/javascript", "self.addEventListener('fetch', () => {});"};

    json::Value body;
    if (post) {
        auto read = json::parse(request.body, 64 * 1024);
        if (!read) return refuse(400);
        body = std::move(*read);
    }
    if (post && path == "/api/join") {
        // The profile first: a child's has no phone, whoever knows the PIN.
        if (!onUi<bool>(context, stopping, [](Launcher& app) { return app.phoneAllowed(); }).value_or(false)) return refuse(403);
        auto name = wideLenient(fieldOf(body, "name"));
        if (name.empty()) name = phone_access::deviceName(request.header("user-agent"));
        std::string key;
        phone_access::Join result;
        { std::lock_guard lock(gate.mutex); result = gate.access.join(fieldOf(body, "pin"), name, now, key); }
        auto out = json::object();
        if (result == phone_access::Join::joined) {
            out.properties["key"] = json::string(key);
            onUi<bool>(context, stopping, [](Launcher& app) { app.phoneJoined(); return true; });
        } else {
            using phone_access::Join;
            out.properties["why"] = json::string(result == Join::wrong ? "wrong" : result == Join::closed ? "closed" : result == Join::locked ? "locked" : result == Join::full ? "full" : "failed");
        }
        return reply(200, out);
    }

    if (get && path.starts_with("/api/picture")) { // An <img> sends no header: a ticket instead.
        { std::lock_guard lock(gate.mutex); if (!gate.access.ticketValid(request.param("t"), now)) return refuse(401); }
        if (path != "/api/picture") return more(context, request, body, stopping).value_or(refuse(404));
        const auto game = onUi<std::optional<Game>>(context, stopping, [id = request.param("id")](Launcher& app) { return app.phoneGame(id); });
        if (!game || !*game) return refuse(404);
        const auto wanted = request.param("kind");
        const auto kind = wanted == "hero" ? ArtworkKind::hero : wanted == "logo" ? ArtworkKind::logo : ArtworkKind::poster;
        const auto cache = coverCacheDirectory();
        auto bytes = cachedArtwork(**game, kind, cache);
        if (bytes.empty() && kind == ArtworkKind::poster) bytes = cachedArtwork(**game, ArtworkKind::cover, cache);
        if (bytes.empty() && !stopping) bytes = artworkForGame(**game, kind, cache, findSteamRoot());
        return pictureReply(bytes);
    }

    std::string ticket;
    {
        std::lock_guard lock(gate.mutex);
        const auto* phone = gate.access.check(request.header("x-launchme-key"), now);
        if (!phone) return refuse(401);
        ticket = gate.access.ticket(*phone, now);
    }
    const auto answer = [&](std::function<json::Value(Launcher&)> work) {
        const auto result = onUi<std::optional<json::Value>>(context, stopping, [work = std::move(work)](Launcher& app) -> std::optional<json::Value> {
            if (!app.phoneAllowed()) return std::nullopt; // Another profile since.
            return work(app);
        });
        return !result ? refuse(503) : !*result ? refuse(403) : reply(200, **result);
    };
    if (get && path == "/api/now") return answer([ticket](Launcher& app) { return app.phoneNow(ticket); });
    if (get && path == "/api/library") return answer([list = request.param("list"), query = request.param("q")](Launcher& app) { return app.phoneLibrary(list, wideLenient(query)); });
    if (get && path == "/api/game") return answer([id = request.param("id")](Launcher& app) { return app.phoneDetails(id); });
    if (post && (path == "/api/play" || path == "/api/install" || path == "/api/pause" || path == "/api/close"))
        return answer([what = path.substr(5), id = fieldOf(body, "id")](Launcher& app) { return ok(app.phoneAct(what, id)); });
    if (post && path == "/api/input") {
        const auto* typed = body.get("text");
        const auto* enter = body.get("enter");
        return answer([press = fieldOf(body, "press"), text = typed ? std::optional(wideLenient(typed->stringOr())) : std::nullopt, send = enter && enter->flag](Launcher& app) {
            const auto& allowed = app.settingsForPhone();
            return ok(text ? allowed.phone_keyboard && app.phoneType(*text, send) : allowed.phone_remote && app.phonePress(press));
        });
    }
    return more(context, request, body, stopping).value_or(refuse(404));
}
}

// ---- What the phone sees -------------------------------------------------------------------------
bool Launcher::phoneAllowed() const { return settings_.phone && !closing_ && profileAllows(profiles::Action::phone); }

namespace {
bool shown(const Game& game) { return isGame(game) && game.visibility == GameVisibility::public_game && game.kind != GameKind::catalog && !placeholderGameName(game.name); }
}

std::optional<Game> Launcher::phoneGame(const std::string& id) const {
    if (id.empty() || !phoneAllowed()) return std::nullopt;
    for (const auto& game : public_library_)
        if (shown(game) && !locallyHidden(game) && gameKey(game) == id && profileSees(game)) return game;
    return std::nullopt;
}

json::Value Launcher::phoneTile(const Game& game) const {
    auto out = json::object();
    out.properties["id"] = json::string(gameKey(game));
    out.properties["name"] = text(game.name);
    out.properties["installed"] = flag(game.installed || game.installation.playable);
    if (steamArtwork(game)) out.properties["app"] = json::number(game.app_id); // Its guides on Steam.
    return out;
}

json::Value Launcher::phoneNow(const std::string& ticket) const {
    auto out = json::object();
    out.properties["lang"] = json::string(languageCode());
    out.properties["ticket"] = json::string(ticket);
    // The look of the screen: the phone's page follows it.
    out.properties["light"] = flag(renderer_.light());
    out.properties["square"] = flag(corners::square);
    const auto chosen = desktop_mode_ ? (settings_.desktop_button_rgb ? settings_.desktop_button_rgb : settings_.desktop_accent_rgb) : (settings_.button_rgb ? settings_.button_rgb : settings_.ui_accent_rgb);
    const int r = static_cast<int>(chosen >> 16 & 255), g = static_cast<int>(chosen >> 8 & 255), b = static_cast<int>(chosen & 255);
    if (std::max({r, g, b}) - std::min({r, g, b}) > 24) { // A colour of the player's; white and grey are the page's own.
        char hex[8]{};
        std::snprintf(hex, sizeof(hex), "#%06x", static_cast<unsigned>(chosen & 0xFFFFFF));
        out.properties["accent"] = json::string(hex);
        out.properties["on_accent"] = json::string(r * 299 + g * 587 + b * 114 > 140000 ? "#0b0c0e" : "#ffffff");
    }
    // What there is to open besides the games.
    auto parts = json::object();
    parts.properties["glance"] = flag(settings_.glance);
    parts.properties["friends"] = flag(settings_.phone_friends && profileAllows(profiles::Action::friends));
    parts.properties["shots"] = flag(settings_.phone_shots && profileAllows(profiles::Action::screenshots));
    parts.properties["remote"] = flag(settings_.phone_remote);
    parts.properties["keyboard"] = flag(settings_.phone_keyboard);
    parts.properties["games"] = flag(settings_.phone_games);
    parts.properties["her"] = flag(phoneHer());
    out.properties["parts"] = std::move(parts);
    json::Value none;
    out.properties["running"] = out.properties["tonight"] = none;
    for (const auto& [key, session] : game_sessions_) {
        if (!session.running() && !session.frozen()) continue;
        const auto game = phoneGame(key);
        if (!game) continue;
        auto running = phoneTile(*game);
        // The mod may connect after the game. A change refreshes the phone's cached Now panel.
        std::shared_ptr<second_screen::Hub> screen;
        { std::lock_guard lock(phone_.shelf->mutex); screen = phone_.shelf->screen; }
        running.properties["screen"] = flag(phoneLivePort() && hasSecondScreen(*game, screen));
        running.properties["time"] = text(hours(session.playedMs() / 60000));
        running.properties["paused"] = flag(session.frozen());
        running.properties["pausable"] = flag(settings_.quick_resume);
        out.properties["running"] = std::move(running);
        if (!session.frozen()) break; // The one being played goes before a suspended one.
    }
    for (const auto& game : playNextGames()) {
        if (!shown(game) || (!game.installed && !game.installation.playable)) continue;
        auto pick = phoneTile(game);
        auto description = storedDescription(game);
        if (description.empty()) {
            GameDetails details;
            completeDetails(details, game);
            description = std::move(details.description);
        }
        pick.properties["description"] = text(description.substr(0, 512));
        out.properties["tonight"] = std::move(pick);
        break;
    }
    std::vector<const Game*> played;
    for (const auto& game : public_library_) if (game.last_played && !appEntry(game) && shown(game) && !locallyHidden(game)) played.push_back(&game);
    const auto most = std::min(recent_most, played.size());
    std::partial_sort(played.begin(), played.begin() + static_cast<std::ptrdiff_t>(most), played.end(), [](const Game* a, const Game* b) { return a->last_played > b->last_played; });
    auto recent = json::array();
    for (size_t i = 0; i < most; ++i) recent.elements.push_back(phoneTile(*played[i]));
    out.properties["recent"] = std::move(recent);
    return out;
}

json::Value Launcher::phoneLibrary(const std::string& list, const std::wstring& query) const {
    auto out = json::object();
    auto lists = json::array(), games = json::array();
    const Category* chosen = nullptr;
    for (const auto& category : library_categories_) {
        if (category.id.empty() || std::none_of(category.games.begin(), category.games.end(), [&](const Game& game) { return shown(game) && !locallyHidden(game); })) continue;
        auto one = json::object();
        one.properties["id"] = json::string(category.id);
        one.properties["name"] = text(category.title);
        lists.elements.push_back(std::move(one));
        if (category.id == list) chosen = &category;
    }
    std::vector<const Game*> found;
    const auto& source = chosen ? chosen->games : public_library_;
    const auto offered = [&](const Game& game) { return shown(game) && !locallyHidden(game); };
    const bool searched = !foldGameTitle(query).empty();
    if (searched) found = findGames(query, source, offered, library_most).games; // The nearest first, as on the big screen.
    else for (const auto& game : source) if (offered(game)) found.push_back(&game);
    if (!chosen && !searched) std::sort(found.begin(), found.end(), [](const Game* a, const Game* b) { return compareTitles(a->name, b->name) < 0; });
    for (size_t i = 0; i < found.size() && i < library_most; ++i) games.elements.push_back(phoneTile(*found[i]));
    out.properties["lists"] = std::move(lists);
    out.properties["games"] = std::move(games);
    return out;
}

json::Value Launcher::phoneDetails(const std::string& id) const {
    const auto game = phoneGame(id);
    if (!game) return json::object();
    auto out = phoneTile(*game);
    out.properties["platform"] = text(activePlatformName(*game));
    out.properties["time"] = text(hours(gamePlaytime(*game).value_or(0)));
    const bool here = game->installed || game->installation.playable;
    out.properties["can_play"] = flag(here && settings_.phone_games);
    out.properties["can_install"] = flag(settings_.phone_games && !here && !game->installation.active() && actionEnabled(*game) && profileAllows(profiles::Action::install));
    return out;
}

// ---- What the phone does -------------------------------------------------------------------------
bool Launcher::phoneAct(const std::string& what, const std::string& id) {
    const auto game = phoneGame(id);
    if (!game || !settings_.phone_games) return false;
    const bool here = game->installed || game->installation.playable;
    if (what == "play" || what == "install") {
        // Never one for the other: "play" on a game removed meanwhile must not start a download.
        if (here != (what == "play") || pending_launch_ || !actionEnabled(*game)) return false;
        if (what == "install" && !profileAllows(profiles::Action::install)) return false;
        launchGame(*game);
        return true;
    }
    const auto session = game_sessions_.find(id);
    if (session == game_sessions_.end()) return false;
    if (what == "close") { closeGame(*game); return true; }
    if (!settings_.quick_resume) return false;
    if (session->second.frozen()) { resumeGame(*game); return true; }
    return freezeGame(id, true);
}

// Keys to launchme's own window and only while it is the one in front: a game never gets them.
bool Launcher::phonePress(const std::string& name) {
    const auto key = remoteKey(name, desktop_mode_);
    if (!key || GetForegroundWindow() != hwnd_) return false;
    phone_.typed.clear();
    return PostMessageW(hwnd_, WM_KEYDOWN, key, 1) && PostMessageW(hwnd_, WM_KEYUP, key, static_cast<LPARAM>(0xC0000001));
}

// The phone sends its whole field: what differs from the last time is erased and typed again.
bool Launcher::phoneType(const std::wstring& typed, bool enter) {
    if (GetForegroundWindow() != hwnd_ || typed.size() > 500) return false;
    if (!textFieldActive()) { phone_.typed.clear(); openKeyboard(); } // The screen's own field, when it has one.
    if (!textFieldActive()) return false;
    size_t same = 0;
    while (same < typed.size() && same < phone_.typed.size() && typed[same] == phone_.typed[same]) ++same;
    for (size_t i = same; i < phone_.typed.size(); ++i) {
        PostMessageW(hwnd_, WM_KEYDOWN, VK_BACK, 1);
        PostMessageW(hwnd_, WM_CHAR, VK_BACK, 1);
        PostMessageW(hwnd_, WM_KEYUP, VK_BACK, static_cast<LPARAM>(0xC0000001));
    }
    for (size_t i = same; i < typed.size(); ++i) if (typed[i] >= L' ') PostMessageW(hwnd_, WM_CHAR, typed[i], 1);
    phone_.typed = typed;
    if (enter) phonePress("ok");
    return true;
}

// ---- Server, phones ------------------------------------------------------------------------------
void Launcher::phoneSave() {
    std::string kept;
    {
        std::lock_guard lock(phone_.gate->mutex);
        if (!phone_.gate->access.takeChanged()) return;
        kept = phone_.gate->access.format();
    }
    if (!atomic_file::write(profileDirectory() / "phones.json", kept)) diagnostics::log("warning", "Phone: the list of phones could not be saved");
}

void Launcher::phoneJoined() {
    phone_.pin.clear(); phone_.qr.reset(); phone_.qr_size = 0;
    phoneSave();
    std::wstring name;
    { std::lock_guard lock(phone_.gate->mutex); if (!phone_.gate->access.phones().empty()) name = phone_.gate->access.phones().back().name; }
    showNotification(NotificationKind::launch, tr(L"Telefon połączony"), name);
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::phoneSync() {
    auto& phone = phone_;
    if (!phoneAllowed()) {
        if (phone.server) { phone.server->stop(); phone.server.reset(); }
        if (phone.live) { phone.live->stop(); phone.live.reset(); }
        std::shared_ptr<second_screen::Hub> screen;
        { std::lock_guard shelf(phone.shelf->mutex); phone.shelf->live.clear(); screen = std::exchange(phone.shelf->screen, nullptr); }
        if (screen) screen->stop();
        phone.failed = false; phone.pin.clear();
        std::lock_guard lock(phone.gate->mutex);
        phone.gate->access.close();
        return;
    }
    const auto port = static_cast<uint16_t>(settings_.phone_port);
    if (phone.server && phone.server->running() && phone.server->port() == port) return;
    phone.addresses = remote::addresses();
    {
        std::lock_guard lock(phone.gate->mutex);
        if (!phone.read) phone.gate->access.parse(file_io::readText(profileDirectory() / "phones.json", 256 * 1024));
        phone.read = true;
        phone.gate->port = port;
        phone.gate->names = {"localhost", "127.0.0.1"};
        for (const auto& address : phone.addresses) phone.gate->names.push_back(utf8Lenient(address.ip));
        for (const auto& name : remote::names()) phone.gate->names.push_back(name);
    }
    if (!phone.server) phone.server = std::make_unique<remote::Server>();
    const Context context{hwnd_, alive_, phone.gate, phone.shelf};
    phone.failed = !phone.server->start(port, [context](const remote::Request& request, const std::atomic_bool& stopping) { return serve(context, request, stopping); }, phone.loopback);
    if (!phone.live) phone.live = std::make_unique<remote::Server>();
    if (phone.failed || !phone.live->start(static_cast<uint16_t>(port + 1), [context](const remote::Request& request, const std::atomic_bool&) { return livePage(context, request); }, phone.loopback)) phone.live.reset();
    if (!phone.shelf->screen && !phone.failed) { // Set here only, on the UI thread.
        auto screen = std::make_shared<second_screen::Hub>();
        if (screen->start(phone.loopback ? static_cast<uint16_t>(port + 2) : second_screen::game_port)) { std::lock_guard lock(phone.shelf->mutex); phone.shelf->screen = std::move(screen); }
        else diagnostics::log("error", "Phone: the second screen's port is taken");
    }
    if (phone.failed) diagnostics::log("error", "Phone: port " + std::to_string(port) + " is taken");
}

namespace {
std::wstring lastSeen(int64_t seen) {
    const auto days = (static_cast<int64_t>(unix_time::now()) - seen) / 86400;
    return tr(L"Ostatnio: ") + (days < 1 ? std::wstring(tr(L"dzisiaj")) : days == 1 ? std::wstring(tr(L"wczoraj")) : std::to_wstring(days) + tr(L" dni temu"));
}
}

void Launcher::phoneShowPin() {
    auto& phone = phone_;
    const auto now = static_cast<int64_t>(unix_time::now());
    int64_t locked = 0;
    phone.pin.clear(); phone.qr.reset(); phone.qr_size = 0;
    {
        std::lock_guard lock(phone.gate->mutex);
        phone.pin = phone.gate->access.open(now);
        phone.pin_until = phone.gate->access.pinUntil();
        locked = phone.gate->access.lockedUntil();
    }
    if (phone.pin.empty()) {
        showNotification(NotificationKind::error, tr(L"Telefon"), locked > now ? tr(L"Za dużo błędnych kodów. Spróbuj za kilka minut.") : tr(L"Nie udało się utworzyć kodu."));
        return;
    }
    if (phone.addresses.empty()) return;
    const auto address = "http://" + utf8Lenient(phone.addresses.front().ip) + ":" + std::to_string(settings_.phone_port) + "/#pin=" + phone.pin;
    try {
        const auto code = qrcodegen::QrCode::encodeText(address.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        auto modules = std::make_shared<std::vector<uint8_t>>();
        phone.qr_size = code.getSize();
        for (int y = 0; y < phone.qr_size; ++y) for (int x = 0; x < phone.qr_size; ++x) modules->push_back(code.getModule(x, y) ? 1 : 0);
        phone.qr = std::move(modules);
    } catch (...) { phone.qr.reset(); phone.qr_size = 0; } // The address and the PIN stand there anyway.
}

void Launcher::pollPhone() {
    auto& phone = phone_;
    const auto now = static_cast<int64_t>(unix_time::now());
    if (!phone.pin.empty()) {
        bool open;
        { std::lock_guard lock(phone.gate->mutex); open = phone.gate->access.opened(now); }
        if (!open) {
            phone.pin.clear(); phone.qr.reset(); phone.qr_size = 0;
            if (settingsOpen() && settings_state_.at(Page::phone)) { buildSettingsRows(); InvalidateRect(hwnd_, nullptr, FALSE); }
        }
    }
    if (phone.server && now >= phone.save_at) { phone.save_at = now + 60; phoneSave(); } // Visits.
}

namespace {
struct PhonePart { Id id; bool AppSettings::*on; wchar_t icon; const wchar_t *title, *about; };
constexpr std::array phone_parts{
    PhonePart{Id::phone_remote, &AppSettings::phone_remote, desktop_ui::glyph::phone, trKey(L"Pilot"), trKey(L"Poruszanie się po ekranie i głośność.")},
    PhonePart{Id::phone_keyboard, &AppSettings::phone_keyboard, desktop_ui::glyph::keyboard, trKey(L"Klawiatura"), trKey(L"Pisanie w polach Launchme z telefonu.")},
    PhonePart{Id::phone_games, &AppSettings::phone_games, desktop_ui::glyph::play, trKey(L"Uruchamianie gier"), trKey(L"Start, instalacja, wstrzymanie i zamknięcie gry. Bibliotekę widać zawsze.")},
    PhonePart{Id::phone_friends, &AppSettings::phone_friends, desktop_ui::glyph::people, trKey(L"Znajomi i czat"), trKey(L"Kto gra i rozmowy ze Steam.")},
    PhonePart{Id::phone_shots, &AppSettings::phone_shots, desktop_ui::glyph::camera, trKey(L"Zrzuty ekranu"), trKey(L"Przeglądanie zrzutów i robienie nowych.")}};
}

void Launcher::phoneHero(settings_ui::Hero& hero) const {
    const auto& phone = phone_;
    hero.phones = true;
    hero.icon = desktop_ui::glyph::phone;
    hero.caption = tr(L"Launchme na telefonie");
    if (!settings_.phone || !phone.server) {
        hero.big = tr(L"Połącz telefon"); hero.line = tr(L"Pilot, biblioteka i drugi ekran w przeglądarce.");
        return;
    }
    if (!phone.pin.empty() && phone.qr) {
        hero.caption = tr(L"Połącz telefon");
        hero.qr = phone.qr; hero.qr_size = phone.qr_size;
        hero.steps = {tr(L"Zeskanuj kod aparatem"), tr(L"Wpisz PIN, jeśli zapyta"), tr(L"Dodaj stronę do ekranu głównego")};
        hero.big = wideLenient(phone.pin.substr(0, 3) + " " + phone.pin.substr(3));
        hero.strong = tr(L"PIN działa dwie minuty, dla jednego telefonu.");
        for (const auto& address : phone.addresses)
            hero.dim.push_back((address.kind == remote::Address::Kind::tailscale ? std::wstring(L"Tailscale: ") : std::wstring()) + address.ip + L":" + std::to_wstring(settings_.phone_port));
        return;
    }
    std::lock_guard lock(phone.gate->mutex);
    const auto& phones = phone.gate->access.phones();
    const auto last = std::max_element(phones.begin(), phones.end(), [](const auto& a, const auto& b) { return a.seen < b.seen; });
    if (last == phones.end()) { hero.big = tr(L"Połącz telefon"); hero.line = tr(L"Zeskanujesz kod aparatem albo wpiszesz adres i PIN."); return; }
    hero.big = last->name; hero.line = lastSeen(last->seen);
    for (const auto& one : phones) if (one.id != last->id && hero.dim.size() < 2) hero.dim.push_back(one.name);
}

// Asystent's big tile: the phone last seen here, or how to connect one.
settings_ui::Row Launcher::phoneTile() const {
    Row row{Id::page, Control::page, tr(L"Telefon"), tr(L"Biblioteka, pilot i klawiatura w przeglądarce telefonu."), tr(L"Połącz telefon")};
    row.page = Page::phone;
    row.key = std::to_string(static_cast<int>(Page::phone));
    row.featured = Featured::phone;
    std::lock_guard lock(phone_.gate->mutex);
    const auto& phones = phone_.gate->access.phones();
    if (const auto last = std::max_element(phones.begin(), phones.end(), [](const auto& a, const auto& b) { return a.seen < b.seen; }); last != phones.end()) {
        row.badge = last->name;
        row.description = settings_.phone ? lastSeen(last->seen) : std::wstring(tr(L"Wyłączone"));
        row.value = tr(L"Otwórz");
    }
    return row;
}

void Launcher::phoneSettingsRows() {
    auto& phone = phone_;
    settings_rows_.push_back({Id::phone, Control::toggle, tr(L"Launchme na telefonie"),
        phone.failed ? tr(L"Port zajęty: ") + std::to_wstring(settings_.phone_port) : std::wstring(tr(L"Biblioteka, uruchamianie gier, pilot i klawiatura. Telefon w tej samej sieci.")), {}, settings_.phone});
    if (!settings_.phone || !phone.server) return;
    if (phone.addresses.empty()) {
        settings_rows_.push_back({Id::phone_pin, Control::action, tr(L"Połącz telefon"), tr(L"Brak sieci: połącz komputer z siecią lokalną albo z Tailscale."), tr(L"Pokaż kod")});
        settings_rows_.back().locked = true;
    } else if (phone.pin.empty()) {
        settings_rows_.push_back({Id::phone_pin, Control::action, tr(L"Połącz telefon"), tr(L"Zeskanujesz kod aparatem albo wpiszesz adres i PIN."), tr(L"Pokaż kod")});
    } else settings_rows_.push_back({Id::phone_pin, Control::action, tr(L"Połącz telefon"), tr(L"Zeskanuj kod aparatem telefonu. PIN działa dwie minuty, dla jednego telefonu."), tr(L"Nowy kod")});
    // What a phone may do: each part is refused by the server too, not only left out of the phone's page.
    for (const auto& part : phone_parts) {
        Row row{part.id, Control::toggle, tr(part.title), tr(part.about), {}, settings_.*part.on};
        row.icon = part.icon;
        if (&part == &phone_parts.front()) row.section = tr(L"Co może telefon");
        settings_rows_.push_back(std::move(row));
    }
    settings_rows_.push_back({Id::phone_second_screen, Control::action, tr(L"Drugi ekran gry"),
        tr(L"Mod w grze może pokazać na telefonie swój drugi obraz i reagować na dotyk. Na początek Balatro."), tr(L"Jak to działa")});
    settings_rows_.back().section = tr(L"Przy grze");
    settings_rows_.back().icon = desktop_ui::glyph::tv;
    settings_rows_.push_back({Id::phone_live_port, Control::text, tr(L"Strona z moda"),
        tr(L"Mapa na żywo albo ekwipunek z moda: port, na którym mod pokazuje swoją stronę. Zobaczysz ją na telefonie przy grze."), settings_.phone_live_port ? std::to_wstring(settings_.phone_live_port) : std::wstring(tr(L"Brak"))});
    std::lock_guard lock(phone.gate->mutex);
    bool first = true;
    for (const auto& one : phone.gate->access.phones()) {
        Row row{Id::phone_paired, Control::action, one.name, lastSeen(one.seen), tr(L"Usuń")};
        row.key = one.id;
        if (first) row.section = tr(L"Połączone telefony");
        first = false;
        settings_rows_.push_back(std::move(row));
    }
}

bool Launcher::phoneSettingsActivate(const Row& row) {
    if (row.id == Id::phone_live_port) {
        settingsTextRow(settings_.phone_live_port ? std::to_wstring(settings_.phone_live_port) : std::wstring{}, [this](const std::wstring& value) {
            int port = 0;
            for (const auto c : value) { if (c < L'0' || c > L'9' || port > 65535) { port = -1; break; } port = port * 10 + (c - L'0'); }
            if (!value.empty() && !phone_live::portAllowed(port)) {
                showNotification(NotificationKind::error, tr(L"Strona z moda"), tr(L"Port to liczba od 1024 do 65535."));
                return false;
            }
            settings_.phone_live_port = port;
            settingsChanged();
            return true;
        }, true);
        return true;
    }
    if (row.id == Id::phone_second_screen) {
        execute_(hwnd_, GameAction{L"https://github.com/uxandai/launchme-plugins/tree/main/mods/balatro-second-screen", {}, {}, ActionKind::open_client});
        audio_.context();
        return true;
    }
    if (const auto part = std::find_if(phone_parts.begin(), phone_parts.end(), [&](const PhonePart& one) { return one.id == row.id; }); part != phone_parts.end()) settings_.*part->on = !(settings_.*part->on);
    else if (row.id == Id::phone) { settings_.phone = !settings_.phone; phoneSync(); }
    else if (row.id == Id::phone_pin) {
        if (row.locked) { navigationBoundary(); return true; }
        phoneShowPin();
    } else if (row.id == Id::phone_paired) {
        { std::lock_guard lock(phone_.gate->mutex); phone_.gate->access.remove(row.key); }
        { std::lock_guard shelf(phone_.shelf->mutex); phone_.shelf->live.clear(); } // An open page of a mod too.
        phoneSave();
    } else return false;
    settingsChanged(); audio_.context();
    return true;
}
