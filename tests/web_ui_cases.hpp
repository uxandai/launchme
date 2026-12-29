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
        {"id":"200000000000000001","name":"Ola","unread":2},{"id":"200000000000000002","name":"Raid w sobotę","unread":0},{"id":"200000000000000003","name":"Kim","unread":1}],
        "friends":[{"id":"100000000000000001","name":"Ola","activity":"Hades II","status":"online"},{"id":"100000000000000002","name":"Kim","activity":"","status":"idle"},{"id":"100000000000000003","name":"Max","activity":"","status":"busy"}]})");
    settle();
    const auto tools = [&] { return std::find_if(app.drawer_page_.rows.begin(), app.drawer_page_.rows.end(), [](const auto& r) { return r.id == Id::tools; }); };
    if (tools() == app.drawer_page_.rows.end() || tools()->actions != std::vector{Id::discord_microphone, Id::discord_sound, Id::discord_leave} || !has(Id::discord_chat) || !has(Id::discord_friend)) return 47023;
    app.panel_.rail = -1; settle();
    if (!capture(L"panel-discord.png")) return 47024;
    app.discordAccept([] { drawer_page::Row r; r.id = Id::discord_microphone; return r; }());
    if (!app.web_.page.muted) return 47025;
    app.discordRead(R"({"page":"app","unread":0,"caller":"Ola","chats":[]})"); settle(); // Its list of friends is remembered.
    if (tools() == app.drawer_page_.rows.end() || tools()->actions != std::vector{Id::discord_answer, Id::discord_decline} || !has(Id::discord_friend)) return 47026;
    if (!capture(L"panel-discord-call.png")) return 47027;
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
        app.web_.test_page = LR"HTML(<!doctype html><title>(4) Discord</title><div class="panels_x">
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
        // Shown, then left: hidden, its page goes on.
        app.openWebDiscord();
        if (!app.web_.discord->shown() || !app.webOwns(app.web_.discord->handle())) return 47045;
        if (captures && !app.web_.discord->captureForTest(std::filesystem::path(folder) / L"web-discord.png")) return 47046;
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
