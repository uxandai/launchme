// Included after LauncherUiTest: launchme on the phone (src/app/phone.cpp) over loopback: joining with the PIN, what the
// phone sees, starting a game, a child's profile, removing the phone; and its page in Settings. Captures: phone-*.png.
#include "../src/net/http.hpp"
#include "../src/app/phone_internal.hpp"
#include "../src/net/json.hpp"
#include "../src/platform/unix_time.hpp"
#include <future>

int LauncherUiTest::phoneApp(HWND window) {
    using settings_ui::Id; using settings_ui::Page; using settings_ui::Row; using settings_ui::Control;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 27500;
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false; app.settings_.show_uninstalled = true;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (uint32_t i = 0; i < 6; ++i) {
        Game game{27600 + i, L"Phone game " + std::to_wstring(i)};
        game.last_played = i < 4 ? 100 + i : 0; game.installed = i != 5;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    app.showCategory(0);
    const auto pump = [&] {
        MSG message{};
        while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
    };
    const auto root_shots = std::filesystem::temp_directory_path() / L"launchme-phone-shots";
    std::filesystem::remove_all(root_shots);
    std::wstring key;
    struct Answer { unsigned status = 0; std::string body; json::Value value; };
    const auto ask = [&](const std::string& path, std::optional<std::string> body = {}, std::wstring headers = {}) {
        const auto url = L"http://127.0.0.1:" + std::to_wstring(app.settings_.phone_port) + std::wstring(path.begin(), path.end());
        if (!key.empty()) headers += L"X-Launchme-Key: " + key + L"\r\n";
        if (body) headers += L"Content-Type: application/json\r\nOrigin: http://127.0.0.1:" + std::to_wstring(app.settings_.phone_port) + L"\r\n";
        auto sent = std::async(std::launch::async, [&] { return httpLocal(url, headers, body ? &*body : nullptr, 4 * 1024 * 1024, 9000); });
        while (sent.wait_for(std::chrono::milliseconds(2)) != std::future_status::ready) pump();
        const auto got = sent.get();
        Answer out{static_cast<unsigned>(got.status), std::string(got.body.begin(), got.body.end()), {}};
        if (auto read = json::parse(out.body, 4 * 1024 * 1024)) out.value = std::move(*read);
        return out;
    };
    const auto field = [](const json::Value& value, const char* name) { const auto* found = value.get(name); return found ? found->stringOr() : std::string{}; };
    const auto capture = [&](const wchar_t* name) {
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        app.notifications_.clear();
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };

    // ---- Off as it comes; on: a server ----
    app.phone_.loopback = true;
    app.phoneSync();
    if (app.phone_.server || app.settings_.phone) return 27501;
    if (phone::remoteKey("menu", false) != VK_HOME || phone::remoteKey("menu", true) != VK_APPS ||
        phone::remoteKey("unknown", false) || phone::remoteKey("ok", true) != VK_RETURN) return 27507;
    app.settings_.phone = true;
    for (int port = 47950; port < 47990; ++port) {
        app.settings_.phone_port = port;
        app.askWhoPlays();
        app.phoneSync();
        if (app.phone_.server) return 27508;
        app.profiles_.store.last = app.profiles_.current;
        app.signInEnter(app.profiles_.current);
        if (app.phone_.server && app.phone_.server->running()) break;
    }
    if (!app.phone_.server || !app.phone_.server->running() || app.phone_.failed) return 27502;
    auto page = ask("/");
    if (page.status != 200 || page.body.find("X-Launchme-Key") == std::string::npos) return 27503;
    if (ask("/icon.png").status != 200 || ask("/icon-192.png").status != 200 ||
        ask("/manifest.webmanifest").body.find("192x192") == std::string::npos) return 27504;
    // Nobody without a key; a page elsewhere in the browser gets nothing.
    if (ask("/api/now").status != 401 || ask("/api/library").status != 401 || ask("/api/play", R"({"id":"27600"})").status != 401) return 27505;
    if (ask("/api/join", R"({"pin":"000000"})", L"Host: evil.example\r\n").status == 200) return 27506;

    // ---- The page in Settings: PIN and QR code ----
    app.phone_.addresses = {{remote::Address::Kind::local, L"192.168.1.20"}, {remote::Address::Kind::tailscale, L"100.101.102.103"}};
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::companion)); app.buildSettingsRows(); app.openSettingsPage(Page::phone);
    if (!capture(L"phone-settings.png")) return 27510;
    const auto rowOf = [&](Id id) { return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& row) { return row.id == id; }); };
    if (rowOf(Id::phone_pin) == app.settings_rows_.end()) return 27511;
    app.phoneSettingsActivate(Row(*rowOf(Id::phone_pin)));
    if (app.phone_.pin.size() != 6 || !app.phone_.qr || !app.settings_rows_.front().hero || app.settings_rows_.front().hero->qr_size < 21) return 27512;
    const auto pin = app.phone_.pin;
    if (!capture(L"phone-pin.png")) return 27513;
    if (field(ask("/api/join", R"({"pin":")" + std::string(pin == "111111" ? "222222" : "111111") + R"("})").value, "why") != "wrong") return 27514;
    auto joined = ask("/api/join", R"({"pin":")" + pin + R"(","name":"Telefon testowy"})");
    const auto got = field(joined.value, "key");
    if (joined.status != 200 || got.size() < 20 || !app.phone_.pin.empty()) return 27515;
    key.assign(got.begin(), got.end());
    if (field(ask("/api/join", R"({"pin":")" + pin + R"("})").value, "key") != "") return 27516; // The PIN lets in one.
    app.buildSettingsRows();
    if (app.settings_rows_.front().hero->big != L"Telefon testowy" || app.settings_rows_.front().hero->qr) return 27518;
    if (rowOf(Id::phone_paired) == app.settings_rows_.end() || rowOf(Id::phone_paired)->title != L"Telefon testowy" || !capture(L"phone-joined.png")) return 27517;
    // The same page in the desktop window.
    app.desktop_mode_ = true; app.buildSettingsRows();
    if (!capture(L"phone-desktop.png")) return 27519;
    app.desktop_mode_ = false; app.buildSettingsRows();
    app.closeSettingsPage(); app.showCategory(0);

    // ---- What it sees and does ----
    app.play_next_ = {play_next::Pick{gameKey(Game{27604, L"Phone game 4"})}};
    PreviewMessage preview{app.preview_.generation(), 27604};
    preview.details.description = L"Build a deck.";
    app.preview_.accept(std::move(preview));
    auto now = ask("/api/now");
    const auto* pick = now.value.get("tonight");
    if (!pick || field(*pick, "description") != "Build a deck.") return 27509;
    const auto* recent = now.value.get("recent");
    if (now.status != 200 || !recent || recent->elements.size() != 4 || field(recent->elements[0], "name") != "Phone game 3" || field(now.value, "ticket").empty()) return 27520;
    const auto* light = now.value.get("light");
    if (!light || light->flag != app.renderer_.light() || !now.value.get("square")) return 27521;
    const auto id = field(recent->elements[0], "id");
    if (ask("/api/picture?kind=poster&id=" + id + "&t=wrong").status != 401) return 27522;
    auto all = ask("/api/library");
    const auto* games = all.value.get("games");
    if (all.status != 200 || !games || games->elements.size() != 6) return 27523;
    if (field(ask("/api/game?id=" + id).value, "name") != "Phone game 3") return 27524;
    dispatched.clear();
    const auto done = [](const Answer& answer) { const auto* value = answer.value.get("ok"); return answer.status == 200 && value && value->flag; };
    if (done(ask("/api/install", R"({"id":")" + id + R"("})")) || !dispatched.empty()) return 27525; // Installed: "install" does nothing.
    if (!done(ask("/api/play", R"({"id":")" + id + R"("})"))) return 27526;
    if (done(ask("/api/play", R"({"id":"nothing"})")) || ask("/api/other").status != 404) return 27527;

    // ---- What a phone may do is refused here, whatever its page shows ----
    app.settings_.phone_games = app.settings_.phone_friends = app.settings_.phone_shots = app.settings_.phone_remote = false;
    if (done(ask("/api/play", R"({"id":")" + id + R"("})")) || ask("/api/friends").status != 403 || ask("/api/shots").status != 403 || ask("/api/volume", R"({"step":1})").status != 403) return 27528;
    if (const auto parts = ask("/api/now").value.get("parts") ? *ask("/api/now").value.get("parts") : json::Value{}; !parts.get("games") || parts.get("games")->flag || !parts.get("keyboard") || !parts.get("keyboard")->flag) return 27529;
    app.settings_.phone_games = app.settings_.phone_friends = app.settings_.phone_shots = app.settings_.phone_remote = true;

    // ---- The other screens ----
    const auto count = [](const Answer& answer, const char* name) { const auto* list = answer.value.get(name); return answer.status == 200 && list ? static_cast<int>(list->elements.size()) : -1; };
    app.settings_.glance = false;
    if (ask("/api/glance?section=2").status != 403) return 27540; // Off in launchme: not on the phone either.
    app.settings_.glance = true;
    app.glance_get_ = [](const std::wstring&, const std::wstring&, size_t) { return HttpResponse{}; }; // No network here.
    if (count(ask("/api/glance?section=2"), "items") < 0 || ask("/api/glance?section=9").status != 404) return 27541;
    if (ask("/api/picture/glance?url=https%3A%2F%2Fexample.org&t=" + field(ask("/api/now").value, "ticket")).status != 404) return 27542; // Only what was shown.
    const auto shots = root_shots / L"Phone game 3";
    std::filesystem::create_directories(shots);
    { const auto png = pngFixture(90, 64, 36); std::ofstream(shots / L"2026-12-20_12-00-00.png", std::ios::binary).write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size())); }
    app.settings_.screenshots_folder = root_shots; app.settings_.screenshots_steam = false;
    const auto gallery = ask("/api/shots");
    if (count(gallery, "shots") != 1) return 27543;
    const auto shot = field(gallery.value.get("shots")->elements[0], "id"), ticket = field(ask("/api/now").value, "ticket");
    std::string escaped;
    for (const char c : shot) { char hex[4]{}; std::snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned char>(c)); escaped += hex; }
    if (ask("/api/picture/shot?id=" + escaped + "&t=" + ticket).status != 200 || ask("/api/picture/shot?id=" + escaped).status != 401 ||
        ask("/api/picture/shot?id=..%2F..%2Fsettings.ini&t=" + ticket).status != 404) return 27544;
    app.fetch_network_friends_ = [](FriendNetwork) { return FriendsResult{}; };
    app.friends_.friends = {FriendInfo{76561190000000001ull, L"Ala", L"Hades", L"", 1}}; app.phone_.friends_at = INT64_MAX; // As read a moment ago.
    if (count(ask("/api/friends"), "friends") != 1 || ask("/api/chat?id=76561190000000001").status != 403) return 27545; // No Aurelia: no chat.
    if (count(ask("/api/achievements?id=" + id), "items") < 0 || ask("/api/achievements?id=nothing").status != 404) return 27546;
    if (ask("/api/her").status != 403) return 27547; // The assistant is off.
    float stepped = 0;
    app.phone_volume_ = [&stepped](float by) { stepped += by; return true; };
    if (!done(ask("/api/volume", R"({"step":1})")) || stepped <= 0 || ask("/api/volume", R"({"step":40})").status != 400) return 27548;

    // ---- A mod's page beside the game: another server, its own address and session ----
    remote::Server mod;
    int mod_port = 0;
    for (int port = 48100; port < 48140 && !mod_port; ++port)
        if (mod.start(static_cast<uint16_t>(port), [](const remote::Request& request, const std::atomic_bool&) { return remote::Response{200, "text/html", "map " + request.target}; }, true)) mod_port = port;
    if (!mod_port || !app.phone_.live || !app.phone_.live->running()) return 27560;
    if (count(ask("/api/live?id=" + id), "pages") != 0) return 27561; // None typed in, none known for this game.
    app.settings_.phone_live_port = mod_port;
    const auto live = ask("/api/live?id=" + id);
    if (count(live, "pages") != 1 || ask("/api/live", R"({"id":")" + id + R"(","port":"22"})").status != 404) return 27562; // Never a port the phone names.
    const auto opened = ask("/api/live", R"({"id":")" + id + R"(","port":")" + std::to_string(mod_port) + R"("})");
    const auto path = field(opened.value, "path");
    if (!done(opened) || !path.starts_with("/launchme-open?t=")) return 27563;
    {
        const auto old_port = app.settings_.phone_port; const auto old_key = std::exchange(key, {});
        const auto there = [&](const std::string& target, std::wstring headers = {}) { app.settings_.phone_port = old_port + 1; auto got = ask(target, {}, std::move(headers)); app.settings_.phone_port = old_port; return got; };
        if (there("/").status != 401 || there("/api/now", L"X-Launchme-Key: " + old_key + L"\r\n").status != 401) return 27564; // No session; the app's key means nothing here.
        std::string session;
        { std::lock_guard lock(app.phone_.shelf->mutex); const auto entry = app.phone_.shelf->live.open(path.substr(path.find('=') + 1), static_cast<int64_t>(unix_time::now())); if (entry) session = entry->session; }
        const auto map = there("/tiles?x=1%202", L"Cookie: launchme_live=" + std::wstring(session.begin(), session.end()) + L"\r\n");
        if (session.empty() || map.status != 200 || map.body != "map /tiles?x=1%202") return 27565;
        key = old_key;
    }

    // ---- Removed: out at once ----
    app.phoneSettingsActivate([&] { Row row{Id::phone_paired, Control::action, L""}; std::lock_guard lock(app.phone_.gate->mutex); row.key = app.phone_.gate->access.phones().front().id; return row; }());
    if (ask("/api/now").status != 401) return 27530;
    app.settings_.phone = false; app.phoneSync();
    return app.phone_.server ? 27531 : 0;
}
