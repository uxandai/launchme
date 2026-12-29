// Discord and the browser inside Launchme (src/app/web_panel.cpp): the switch, the panel's section, the widgets, the category's
// rows, and both windows with a page of the test's own (WebView2 answers every address with it; nothing goes to the network).
int LauncherUiTest::webIntegrations(HWND window) {
    using Section = side_panel::Section;
    using drawer_page::Id;
    using settings_ui::Category;
    using Set = settings_ui::Id;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.companion = false; app.settings_.glance = true; app.place_scan_ = false;
    app.fetch_friend_avatar_ = [](const FriendInfo&) { return std::vector<uint8_t>{}; };
    if (!app.renderer_.initialize(window)) return 47000;
    wchar_t folder[4096]{};
    const bool captures = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096) > 0;
    const auto settle = [&] { for (int i = 0; i < 60; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const wchar_t* name) { if (!captures) { app.paint(); return true; } return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); }); };
    const auto row = [&](Set id) { return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& r) { return r.id == id; }); };
    const auto pageRow = [&](settings_ui::Page page) { return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& r) { return r.id == Set::page && r.page == page; }); };
    const auto section = [&] { const auto items = app.panelItems(); return std::find_if(items.begin(), items.end(), [](const auto& item) { return item.section == Section::discord; }) != items.end(); };
    const auto category = [&] { app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(Category::companion)); app.settings_state_.options = true; app.buildSettingsRows(); };
    const auto activate = [&](Set id) {
        const auto found = row(id); if (found == app.settings_rows_.end()) return false;
        app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(found - app.settings_rows_.begin()); app.ensureSettingVisible();
        app.settingsActivate(); return true;
    };
    app.settings_.panel_combined = true;
    for (int i = 0; i < 6; ++i) {
        Game game; game.kind = GameKind::store; game.source = GameSource::epic; game.source_id = "web-" + std::to_string(i); game.name = L"Game " + std::to_wstring(i + 1); game.installed = true;
        app.store_library_.push_back(std::move(game));
    }
    app.buildShelves();
    app.showCategory(0); settle();

    // ---- Integracje i AI ----------------------------------------------------------------------------------
    category(); settle();
    const auto discord = pageRow(settings_ui::Page::discord), moonlight = pageRow(settings_ui::Page::sunshine), browser = pageRow(settings_ui::Page::browser);
    const auto glance = row(Set::glance), stores = row(Set::store_hub);
    if (discord == app.settings_rows_.end() || moonlight == app.settings_rows_.end() || browser == app.settings_rows_.end() || stores == app.settings_rows_.end()) return 47001;
    if (!(discord < moonlight && moonlight < browser && browser < glance && glance < stores) || discord->badge.empty()) return 47002;
    if (std::any_of(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& r) { return r.featured == settings_ui::Featured::none && r.app.empty() && !r.icon; })) return 47035; // A picture before each.
    if (!capture(L"settings-integrations.png")) return 47003;
    if (app.settings_.discord_web || section()) return 47004; // Off until it is asked for.
    app.openSettingsPage(settings_ui::Page::discord); settle();
    if (row(Set::discord_web) == app.settings_rows_.end() || row(Set::discord_web_start) != app.settings_rows_.end() || row(Set::discord_program) == app.settings_rows_.end()) return 47005;
    if (!activate(Set::discord_web) || !app.settings_.discord_web || row(Set::discord_web_start) == app.settings_rows_.end()) return 47006;
    settle();
    // The game on the profile: offered once Launchme has its number at Discord, off by default.
    if ((row(Set::discord_presence) != app.settings_rows_.end()) == app.web_.presence_application.empty()) return 47036;
    app.web_.presence_application = "1"; app.buildSettingsRows();
    if (row(Set::discord_presence) == app.settings_rows_.end() || app.settings_.discord_presence || !activate(Set::discord_presence) || !app.settings_.discord_presence) return 47037;
    if (!capture(L"settings-discord.png")) return 47007;
    {
        Game played{620, L"Portal 2"}; played.installed = true;
        const auto key = gameKey(played);
        const auto track = [&](const Game& game, uint64_t since) {
            app.game_sessions_.insert_or_assign(gameKey(game), GameSession(since)).first->second.observe(GameActivity::running, since);
            std::lock_guard lock(app.game_activity_jobs_->mutex);
            app.game_activity_jobs_->active[gameKey(game)] = launcher_queues::TrackedGame{game};
        };
        if (app.presenceActivity()) return 47038;
        track(played, GetTickCount64());
        const auto shown = app.presenceActivity();
        if (!shown || shown->game != "Portal 2" || std::abs(shown->started - static_cast<int64_t>(unix_time::now())) > 2) return 47039;
        // Hidden while it runs, or private: nothing. A private one started after a public one: nothing either.
        app.library_state_.hidden.insert(app.hiddenKey(played));
        if (app.presenceActivity()) return 47040;
        app.library_state_.hidden.clear();
        if (!app.presenceActivity()) return 47041;
        Game secret{400, L"Portal"}; secret.visibility = GameVisibility::private_game;
        track(secret, GetTickCount64() + 5);
        if (app.presenceActivity()) return 47042;
        app.settings_.discord_presence = false;
        app.game_sessions_.erase(gameKey(secret));
        if (app.presenceActivity()) return 47043;
        app.game_sessions_.erase(key);
        std::lock_guard lock(app.game_activity_jobs_->mutex);
        app.game_activity_jobs_->active.clear();
    }
    app.back();
    app.openSettingsPage(settings_ui::Page::browser); settle();
    if (row(Set::web_open) == app.settings_rows_.end() || app.browserTile() || row(Set::web_pages_reset) != app.settings_rows_.end()) return 47008;
    if (!activate(Set::web_tile) || !app.browserTile()) return 47009;
    if (!capture(L"settings-browser.png")) return 47010;
    app.webKeep(L"https://example.org/", L"Example");
    if (app.webPages().size() != web_address::suggested().size() + 1 || !app.settings_.web_pages_own) return 47011;
    app.webKeep(L"https://example.org/", {}); // Again: off it.
    if (app.webPages() != web_address::suggested()) return 47012;
    app.buildSettingsRows();
    if (!activate(Set::web_pages_reset) || app.settings_.web_pages_own) return 47013;
    for (int i = 0; i < 6 && app.settingsOpen(); ++i) app.back();
    if (app.settingsOpen()) return 47014;
    app.showCategory(0); settle();

    // ---- The panel ----------------------------------------------------------------------------------------
    app.toggleFriendsDrawer(); settle();
    if (!app.friends_open_) return 47019;
    const auto items = app.panelItems();
    const auto friends = std::find_if(items.begin(), items.end(), [](const auto& item) { return item.section == Section::friends; });
    if (friends == items.end() || friends + 1 == items.end() || (friends + 1)->section != Section::discord) return 47020; // Right under them.
    const auto has = [&](Id id) { return std::any_of(app.drawer_page_.rows.begin(), app.drawer_page_.rows.end(), [&](const auto& r) { return r.id == id; }); };
    app.panelShow(Section::discord); settle();
    if (app.panelSection() != Section::discord || !has(Id::discord_open) || has(Id::discord_chat)) return 47021;
    app.discordRead(R"({"page":"login","unread":0})"); settle();
    if (!capture(L"panel-discord-login.png")) return 47022;
    app.discordRead(R"({"page":"asking"})"); settle();
    if (!has(Id::discord_open) || app.drawer_page_.rows.size() != 2) return 47031;
    app.discordRead(R"({"page":"app","unread":3,"muted":false,"deafened":false,"voice":{"channel":"Wieczorne granie"},"chats":[
        {"id":"200000000000000001","name":"Ola","avatar":"https://cdn.discordapp.com/avatars/1/a.webp?size=32","unread":2},{"id":"200000000000000002","name":"Raid w sobotę","line":"5 członków"},{"id":"200000000000000003","name":"Kim","unread":120},
        {"id":"200000000000000004","name":"Max","line":"Hades II"},{"id":"200000000000000005","name":"Iga"},{"id":"200000000000000006","name":"Jan"},{"id":"200000000000000007","name":"Ewa"},{"id":"200000000000000008","name":"Leo"},
        {"id":"200000000000000009","name":"Tom"},{"id":"200000000000000010","name":"Ada"},{"id":"200000000000000011","name":"Za dużo"}]})");
    settle();
    const auto tools = [&] { return std::find_if(app.drawer_page_.rows.begin(), app.drawer_page_.rows.end(), [](const auto& r) { return r.id == Id::tools; }); };
    if (tools() == app.drawer_page_.rows.end() || tools()->actions != std::vector{Id::discord_microphone, Id::discord_sound, Id::discord_leave} || !has(Id::discord_chat) || has(Id::discord_channel)) return 47023;
    const auto count = [&](Id id) { return std::count_if(app.drawer_page_.rows.begin(), app.drawer_page_.rows.end(), [&](const auto& r) { return r.id == id; }); };
    if (count(Id::discord_chat) != 10) return 47080;
    // The channels opened last: three, the newest first, each once; a server's page has no conversations, which stay.
    for (const auto* one : {"1", "2", "3", "4", "3"})
        app.discordRead(std::string(R"({"page":"app","unread":0,"voice":{"channel":"Wieczorne granie"},"chats":[],"here":{"server":"300000000000000001","id":"40000000000000000)") + one + R"(","name":"kanał-)" + one +
                        R"(","place":"Ekipa","icon":"https://cdn.discordapp.com/icons/3/i.webp"}})");
    settle();
    const auto& channels = app.settings_.discord_channels;
    if (channels.size() != 3 || channels[0].name != L"kanał-3" || channels[1].name != L"kanał-4" || channels[2].name != L"kanał-2" || count(Id::discord_channel) != 3 || count(Id::discord_chat) != 10) return 47081;
    if (std::any_of(app.web_.page.chats.begin(), app.web_.page.chats.end(), [](const auto& chat) { return chat.unread != 0; })) return 47082; // Read there meanwhile.
    app.web_.page.chats[0].unread = 2; app.web_.page.chats[2].unread = 120;
    {
        std::vector<uint8_t> pixels(96 * 96 * 4, 255);
        for (size_t i = 0; i < pixels.size(); i += 4) { pixels[i] = static_cast<uint8_t>(i / 4 % 96 * 2); pixels[i + 1] = static_cast<uint8_t>(i / 384 * 2); }
        const auto picture = image_codec::encodePng({image_codec::Format::png, 96, 96, std::move(pixels)});
        std::atomic_int asked = 0;
        app.fetch_discord_picture_ = [&](const std::wstring& url) { ++asked; return url.starts_with(L"https://cdn.discordapp.com/") && url.ends_with(L".png?size=128") ? picture : std::vector<uint8_t>{}; };
        app.drawerPageBuild();
        const auto pictured = [&] { return std::count_if(app.drawer_page_.rows.begin(), app.drawer_page_.rows.end(), [](const auto& r) { return r.kind == drawer_page::Kind::person && !r.images.empty(); }); };
        for (const auto end = GetTickCount64() + 10000; pictured() != 4 && GetTickCount64() < end; Sleep(5)) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
        }
        if (pictured() != 4 || asked != 2) return 47083; // Three of one server and Ola's.
        app.drawerPageBuild();
        if (asked != 2) return 47084;
        app.fetch_discord_picture_ = {};
    }
    app.panel_.rail = -1; settle();
    if (!capture(L"panel-discord.png")) return 47024;
    app.discordAccept([] { drawer_page::Row r; r.id = Id::discord_microphone; return r; }());
    if (!app.web_.page.muted) return 47025;
    app.discordRead(R"({"page":"app","unread":0,"caller":"Ola","chats":[]})"); settle(); // Its conversations are remembered.
    if (tools() == app.drawer_page_.rows.end() || tools()->actions != std::vector{Id::discord_answer, Id::discord_decline} || !has(Id::discord_chat)) return 47026;
    if (!capture(L"panel-discord-call.png")) return 47027;
    {
        const auto kept = app.web_.page;
        app.discordRead(R"({"page":"login","unread":0})");
        if (!app.settings_.discord_channels.empty() || has(Id::discord_channel) || has(Id::discord_chat)) return 47085; // Signed out: nobody's.
        app.web_.page = kept;
    }
    app.discordRead("nonsense");
    if (!app.web_.page.caller) return 47028;
    app.panelShow(Section::widgets); settle();
    const auto board = app.dashboardLayout();
    if (!board.find(static_cast<int>(friends_layout::dashboard::Tile::browser)) || app.discordLine().find(L"Ola") == std::wstring::npos) return 47029;
    if (!capture(L"panel-widgets-browser.png")) return 47030;
    app.closeFriends(); settle();

    // ---- A call, with the launcher in front ----------------------------------------------------------------
    {
        app.notifications_.clear(); app.web_.page = {};
        app.showNotification(NotificationKind::launch, L"Something else", L"");
        app.discordRead(R"({"page":"app","unread":0,"caller":"Ola","chats":[]})");
        if (app.notifications_.size() != 2 || app.notifications_.front().discord != Notification::Discord::call || app.notifications_.front().buttons() != 2 || !app.noticeOffers()) return 47061;
        app.discordRead(R"({"page":"app","unread":0,"caller":"Ola","chats":[]})");
        if (app.notifications_.size() != 2) return 47062; // Still the same call.
        settle();
        if (!capture(L"notification-call.png")) return 47063;
        app.discordRead(R"({"page":"app","unread":0,"chats":[]})");
        if (app.notifications_.size() != 1 || app.noticeOffers()) return 47064; // Given up.
        app.discordRead(R"({"page":"app","unread":0,"caller":"Kim","chats":[]})");
        if (!app.noticePress(1) || app.noticeOffers() || app.noticePress(5)) return 47065;
        app.web_.page = {}; app.notifications_.clear(); app.achievement_toasts_.clear();
    }

    // ---- Their windows ------------------------------------------------------------------------------------
    if (BrowserWindow::runtimeAvailable()) {
        const auto wait = [&](const std::function<bool()>& done) {
            for (const auto end = GetTickCount64() + 20000; GetTickCount64() < end; Sleep(10)) {
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
                if (done()) return true;
            }
            return false;
        };
        app.web_.page = {};
        app.web_.test_page = LR"HTML(<!doctype html><title>(4) Discord | #general | Our server</title><a href="/channels/300000000000000001/400000000000000001">#</a><div class="panels_x">
            <div class="connection_x"><a href="/channels/1/2">Raid</a><button aria-label="Disconnect" onclick="this.closest('.connection_x').remove()">x</button></div>
            <button role="switch" aria-checked="false" aria-label="Mute" onclick="this.setAttribute('aria-checked', 'true')">m</button>
            <button role="switch" aria-checked="false" aria-label="Deafen">d</button></div>
            <ul><li><a href="/channels/@me/200000000000000001"><div class="name_x">Ola</div></a><div class="numberBadge_x">2</div></li></ul>)HTML";
        app.openWebDiscord(true);
        if (!app.web_.discord || app.web_.discord->shown() || !wait([&] { return app.web_.discord->status() == WebWindow::Status::ready; })) return 47040;
        app.web_.discord->sampleEvery(100);
        if (!wait([&] { return app.web_.page.page == discord_page::Page::app; })) return 47041;
        const auto& page = app.web_.page;
        if (page.unread != 4 || !page.voice || page.voice->channel != L"Raid" || page.muted || page.chats.size() != 1 || page.chats[0].unread != 2 || page.chats[0].name != L"Ola") return 47042;
        const auto press = [&](Id id) { drawer_page::Row r; r.id = id; app.discordAccept(r); app.web_.page.muted = false; app.web_.page.voice = discord_page::Voice{}; };
        press(Id::discord_microphone);
        if (!wait([&] { return app.web_.page.muted; })) return 47043; // Read back from the page.
        press(Id::discord_leave);
        if (!wait([&] { return !app.web_.page.voice; })) return 47044;
        {   // A channel: its page, read back from its address and title.
            drawer_page::Row to; to.id = Id::discord_channel; to.key = L"300000000000000001/400000000000000001";
            app.discordAccept(to);
            if (!wait([&] { return !app.settings_.discord_channels.empty(); })) return 47086;
            const auto& one = app.settings_.discord_channels.front();
            if (one.id != "400000000000000001" || one.name != L"general" || one.place != L"Our server") return 47087;
            app.web_.discord->leave();
        }
        // Shown, then left: hidden, its page goes on.
        app.openWebDiscord();
        if (!app.web_.discord->shown() || !app.webOwns(app.web_.discord->handle())) return 47045;
        if (captures && !app.web_.discord->captureForTest(std::filesystem::path(folder) / L"web-discord.png")) return 47046;
        {   // Esc held hides it once it is let go; a short press does not.
            const HWND page_window = app.web_.discord->handle();
            const auto escape = [&](unsigned ms) {
                SendMessageW(page_window, WM_KEYDOWN, VK_ESCAPE, 1);
                const auto end = GetTickCount64() + ms;
                wait([&] { return GetTickCount64() >= end; });
            };
            const auto up = [&] { SendMessageW(page_window, WM_KEYUP, VK_ESCAPE, 0xC0000001); const auto end = GetTickCount64() + 60; wait([&] { return GetTickCount64() >= end; }); };
            escape(200);
            if (captures && !app.web_.discord->captureForTest(std::filesystem::path(folder) / L"web-discord-hold.png")) return 47088;
            up();
            if (!app.web_.discord->shown()) return 47089;
            escape(800);
            if (!app.web_.discord->shown()) return 47090; // Not under the finger.
            up();
            if (app.web_.discord->shown()) return 47091;
            app.openWebDiscord();
            PadReading held{}; uint64_t at = GetTickCount64();
            app.web_.discord->pad(held, at += 20); held.buttons = XINPUT_GAMEPAD_DPAD_DOWN; app.web_.discord->pad(held, at += 20);
            if (captures && !app.web_.discord->captureForTest(std::filesystem::path(folder) / L"web-discord-pad.png")) return 47092;
        }
        app.web_.discord->leave();
        if (app.web_.discord->shown() || !app.web_.discord->isOpen() || app.webOwns(app.web_.discord->handle())) return 47047;
        {
            // In the desktop window: a page beside the sidebar. The window itself is hidden here, so its page is too.
            app.desktop_mode_ = true; app.showCategory(0); settle();
            app.openWebDiscord();
            if (!app.discordDocked() || app.desktopActiveEntry() != app.desktopEntryIndex("discord")) return 47070;
            settle();
            if (!app.discordDocked() || !capture(L"desktop-discord.png")) return 47071;
            app.desktopKey(VK_ESCAPE, false);
            if (app.discordDocked() || !app.web_.discord->isOpen()) return 47072;
            const RECT place{-5000, -5000, -4000, -4400}; // Off every screen.
            app.web_.discord->dock(window, place);
            RECT at{}; GetWindowRect(app.web_.discord->handle(), &at);
            if (!app.web_.discord->shown() || !EqualRect(&at, &place)) return 47073;
            if (captures && !app.web_.discord->captureForTest(std::filesystem::path(folder) / L"web-discord-docked.png")) return 47074;
            app.web_.discord->hide();
            if (app.web_.discord->shown() || !app.web_.discord->isOpen()) return 47075;
            app.desktop_mode_ = false; app.showCategory(0); settle();
        }
        // Turned off: it ends.
        app.settings_.discord_web = false; app.runtime_started_ = true; app.tickWeb(); app.runtime_started_ = false;
        if (app.web_.discord || app.web_.page.page != discord_page::Page::loading) return 47048;

        app.web_.test_page = L"<!doctype html><title>Test page</title><h1>Test</h1><input>";
        app.openWebBrowser(L"https://example.org/");
        if (!app.web_.browser || !app.web_.browser->shown() || !wait([&] { return app.web_.browser->status() == WebWindow::Status::ready; })) return 47050;
        PadReading pad{}; uint64_t now = GetTickCount64();
        const auto button = [&](WORD one) { pad.buttons = 0; app.web_.browser->pad(pad, now += 20); pad.buttons = one; app.web_.browser->pad(pad, now += 20); };
        button(XINPUT_GAMEPAD_X);
        if (!app.web_.browser->keyboardForTest()) return 47051;
        if (captures && !app.web_.browser->captureForTest(std::filesystem::path(folder) / L"web-browser-keyboard.png")) return 47052;
        button(XINPUT_GAMEPAD_B);
        if (app.web_.browser->keyboardForTest() || !app.web_.browser->isOpen()) return 47053;
        if (captures && !app.web_.browser->captureForTest(std::filesystem::path(folder) / L"web-browser.png")) return 47054;
        button(pad_guide);
        if (app.web_.browser->isOpen()) return 47055;
        // The same press of Guide opens nothing else.
        app.toggleGameOverlay();
        if (app.gameOverlayOpen()) return 47056;
    }
    // A profile without the web: neither.
    app.settings_.discord_web = false;
    if (section()) return 47060;
    return 0;
}
