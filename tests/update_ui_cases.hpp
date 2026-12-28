// Included after LauncherUiTest: Launchme's own updates (src/app/updates.cpp) with a fake GitHub,
// a package built here and a recorded restart. A newer release brings one notification (none for a
// skipped version, unless asked), System → Aktualizacje's row and the desktop top bar's icon; one
// click downloads, checks the SHA-256, unpacks and swaps the files in a folder of the test's own,
// then "restarts". A game in progress, a damaged package and a failed restart are refused or
// rolled back. The next start removes the old files and shows Co nowego once.
// Captures: updates-*.png.
int LauncherUiTest::updates(HWND window) {
    using Phase = Launcher::UpdateState::Phase;
    using Modal = Launcher::Modal;
    const auto root = userConfigDirectory() / L"update-fixture";
#if !defined(_WIN32) && !defined(__APPLE__)
    return 0; // Only an AppImage updates itself on Linux: tests/updater_tests.cpp.
#endif
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    const auto app_dir = root / L"app";
    std::filesystem::create_directories(app_dir / L"plugin-packages");
    if (!atomic_file::write(app_dir / L"launchme.exe", std::string("old exe")) ||
        !atomic_file::write(app_dir / L"plugin-packages" / L"launchme.store.zip", std::string("private"))) return 9200;
    // The release's package: built here, its SHA-256 measured.
    const auto package = root / L"package.zip";
    {
        mz_zip_archive zip{};
        if (!mz_zip_writer_init_heap(&zip, 0, 0)) return 9201;
        const std::pair<const char*, std::string> entries[]{{"launchme/launchme.exe", "new exe"}, {"launchme/plugin-packages/launchme.howlongtobeat.zip", "hltb"}};
        for (const auto& [name, content] : entries)
            if (!mz_zip_writer_add_mem(&zip, name, content.data(), content.size(), static_cast<mz_uint>(MZ_DEFAULT_LEVEL))) return 9201;
        void* data = nullptr; size_t size = 0;
        if (!mz_zip_writer_finalize_heap_archive(&zip, &data, &size)) return 9201;
        const std::string bytes(static_cast<char*>(data), size);
        mz_zip_writer_end(&zip);
        if (!atomic_file::write(package, bytes)) return 9201;
    }
    const auto sha = updater::sha256File(package);
    const auto size = std::filesystem::file_size(package);
    std::string answer_digest = sha;
#ifdef __APPLE__
    const std::string asset = plugins::host_architecture == "macos-arm64" ? "-macos-arm64.zip" : "-macos-x64.zip";
#else
    const std::string asset = "-win64.zip";
#endif
    const auto release = [&](const std::string& tag) {
        return R"({"tag_name":"v)" + tag + R"(","html_url":"https://github.com/uxandai/launchme/releases/tag/v)" + tag +
               R"(","body":"# launchme )" + tag + R"( \u00b7 Fixture\n\n### Install\n\n1. Unpack.\n\n### New\n\n- **Achievement card**: name, date and rarity.\n\nSHA-256: `x`\n","assets":[{"name":"launchme-)" + tag +
               asset + R"(","browser_download_url":"https://github.com/uxandai/launchme/releases/download/v)" + tag + "/launchme-" + tag +
               asset + R"(","size":)" + std::to_string(size) + R"(,"digest":"sha256:)" + answer_digest + R"("}]})";
    };

    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false;
    app.overlay_backend_.foreground = [window] { return window; };
    if (!app.renderer_.initialize(window)) return 9202;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    library->games = {Game{9201, L"Update fixture"}};
    app.onLibrary(std::move(library)); app.showCategory(0);
    app.app_version_ = L"0.1.7";
    app.update_app_dir_ = app_dir;
    std::string latest = "0.1.8";
    int asked = 0;
    app.update_get_ = [&](const std::wstring& url) {
        ++asked;
        if (url == updater::all_url) { // The beta channel's list: a beta before the stable one.
            auto beta = release("0.2.0-beta");
            beta.insert(1, R"("prerelease":true,)");
            const auto body = "[" + beta + "," + release(latest) + "]";
            return HttpResponse{200, std::vector<uint8_t>(body.begin(), body.end())};
        }
        if (url != updater::latest_url) return HttpResponse{404};
        const auto body = release(latest);
        return HttpResponse{200, std::vector<uint8_t>(body.begin(), body.end())};
    };
    bool damaged = false;
    app.update_download_ = [&](const updater::Release& r, const std::filesystem::path& part, const std::function<void(uint64_t)>& progress) {
        if (r.package_url.find(L"launchme-" + r.version + L"-win64.zip") == std::wstring::npos) return false;
        progress(r.package_size / 2);
        std::error_code ec;
        if (!std::filesystem::copy_file(package, part, std::filesystem::copy_options::overwrite_existing, ec)) return false;
        if (damaged) { std::ofstream out(part, std::ios::binary | std::ios::app); out << "x"; }
        progress(r.package_size);
        return true;
    };
    std::vector<std::filesystem::path> restarted;
    bool restart_works = true;
    app.update_restart_ = [&](const std::filesystem::path& exe) { restarted.push_back(exe); return restart_works; };
    const auto pump = [&](auto done) {
        const auto end = GetTickCount64() + 8000;
        while (!done() && GetTickCount64() < end) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE))
                app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            Sleep(5);
        }
        return done();
    };
    const auto settled = [&] { return app.update_.phase != Phase::checking && app.update_.phase != Phase::downloading; };
    const auto captureOf = [&](Launcher& shown, const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) { shown.paint(); return true; }
        return shown.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { shown.paint(); });
    };
    const auto capture = [&](const wchar_t* name) { return captureOf(app, name); };
    const auto row = [&]() -> const settings_ui::Row* {
        const auto found = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& r) { return r.id == settings_ui::Id::update; });
        return found == app.settings_rows_.end() ? nullptr : &*found;
    };

    // A click on the row or the icon asks first.
    const auto asked_first = [&](Launcher& shown) {
        shown.updateAction();
        if (!shown.whatsNewOpen() || shown.update_.phase != Phase::idle || shown.whats_new_.notes.name != L"Fixture" || shown.whats_new_.second.empty() ||
            shown.whats_new_.title.find(L"0.1.8 \u00B7 Fixture") == std::wstring::npos || shown.whats_new_.subtitle.find(L"0.1.7 \u2192 0.1.8") == std::wstring::npos) return 9236;
        if (!captureOf(shown, L"updates-ask.png")) return 9237;
        shown.whatsNewKey(VK_LEFT);
        if (shown.whats_new_.focus != 1) return 9238;
        shown.whatsNewKey(VK_RETURN); // Później.
        return shown.whatsNewOpen() || shown.update_.phase != Phase::idle || !shown.updateAvailable() ? 9239 : 0;
    };
    std::wstring long_notes = L"# launchme 0.1.8 \u00B7 Fixture\n\n## New\n- **Achievement card**: the name, the date and how rare it is, on one card.\n- **Who is playing?** A sign-in screen when Launchme starts: the whole screen in TV mode, a small panel in the window.\n\n## Changed\n- Buttons are the same on every screen.\n\n## Fixed\n";
    for (int i = 0; i < 24; ++i) long_notes += L"- Another fix in this version, line " + std::to_wstring(i) + L".\n";

    // On by default; the same version is no update.
    if (!app.settings_.update_check || app.updateAvailable()) return 9203;
    latest = "0.1.7";
    app.checkForUpdate(false);
    if (!pump(settled) || app.updateAvailable() || !app.notifications_.empty()) return 9204;
    // A newer one: one notification pointing to System, the row, the desktop icon.
    latest = "0.1.8";
    app.checkForUpdate(false);
    if (!pump(settled) || !app.updateAvailable() || app.update_.available->version != L"0.1.8" || app.update_.available->sha256 != sha) return 9205;
    if (app.notifications_.size() != 1 || app.notifications_.front().title.find(L"0.1.8") == std::wstring::npos ||
        app.notifications_.front().subtitle.find(L"System") == std::wstring::npos) return 9206;
    app.checkForUpdate(false);
    if (!pump(settled) || app.notifications_.size() != 1) return 9207; // Once per version.
    const auto tools = app.desktopTools();
    if (tools.empty() || tools.front() != desktop_ui::Tool::update) return 9208;
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::system)); app.buildSettingsRows();
    app.openSettingsPage(settings_ui::Page::system_updates);
    { // The channels: beta finds the pre-release, stable takes it back; a running beta stays on its channel by itself.
        const auto channel = [&]() -> const settings_ui::Row* {
            const auto found = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& r) { return r.id == settings_ui::Id::update_channel; });
            return found == app.settings_rows_.end() ? nullptr : &*found;
        };
        const auto notices = app.notifications_.size();
        if (!channel() || channel()->choice != 0 || app.betaChannel()) return 9250;
        app.settings_state_.choice = 1; app.settingsChoose(*channel());
        if (!app.betaChannel() || !pump(settled) || !app.updateAvailable() || app.update_.available->version != L"0.2.0-beta" || !app.update_.available->beta) return 9251;
        app.buildSettingsRows();
        if (!channel() || channel()->choice != 1 || !capture(L"updates-channel-beta.png")) return 9252;
        app.settings_state_.choice = 0; app.settingsChoose(*channel());
        if (app.betaChannel() || !pump(settled) || !app.updateAvailable() || app.update_.available->version != L"0.1.8") return 9253;
        app.settings_.update_channel = AppSettings::UpdateChannel::automatic;
        app.app_version_ = L"0.2.0-beta";
        if (!app.betaChannel()) return 9254;
        app.app_version_ = L"0.1.7";
        if (app.betaChannel()) return 9255;
        app.notifications_.resize(notices); app.buildSettingsRows();
    }
#ifdef __APPLE__ // Announced; the player replaces the application from the release's page.
    if (!row() || row()->title.find(L"0.1.8") == std::wstring::npos || row()->value != tr(L"Otwórz stronę")) return 9209;
    if (!capture(L"updates-settings.png")) return 9210;
    // What it brings, with two buttons; the second and Esc leave everything as it was.
    dispatched.clear();
    if (const int code = asked_first(app)) return code;
    { // The notes of a real release, long enough to scroll, in both modes.
        Launcher desk;
        desk.hwnd_ = window; desk.execute_ = fakeExecute;
        desk.settings_.launch_animation = false; desk.settings_.tour_done = true; desk.settings_.glance = desk.settings_.companion = false;
        desk.overlay_backend_.foreground = [window] { return window; };
        if (!desk.renderer_.initialize(window)) return 9240;
        desk.desktop_mode_ = true; desk.audio_.setDesktop(true);
        auto games = std::make_unique<LibraryMessage>(); games->account = 1;
        games->games = {Game{9201, L"Update fixture"}};
        desk.onLibrary(std::move(games)); desk.showCategory(0);
        desk.app_version_ = L"0.1.7"; desk.update_.available = app.update_.available;
        desk.updateAction();
        if (!desk.whatsNewOpen() || desk.whats_new_.notes.name != L"Fixture") return 9241;
        if (!captureOf(desk, L"updates-ask-desktop.png")) return 9242;
        desk.whatsNewKey(VK_ESCAPE);
        desk.openWhatsNew(L"0.1.8", long_notes);
        if (!captureOf(desk, L"updates-whats-new-desktop.png")) return 9243;
        desk.whatsNewScroll(1e9f);
        if (desk.whats_new_.scroll <= 0 || desk.whats_new_.scroll != desk.whats_new_.range()) return 9244; // To its very end.
    }
    app.openWhatsNew(L"0.1.8", long_notes);
    if (!capture(L"updates-whats-new.png")) return 9245;
    app.whatsNewKey(VK_END);
    if (app.whats_new_.scroll <= 0 || app.whats_new_.scroll != app.whats_new_.range()) return 9246;
    app.whatsNewKey(VK_RETURN);
    app.updateAction(true);
    return dispatched.size() == 1 && dispatched.front() == L"https://github.com/uxandai/launchme/releases/tag/v0.1.8" ? 0 : 9211;
#endif
    if (!row() || row()->title.find(L"0.1.8") == std::wstring::npos ||
        row()->value != L"Aktualizuj") return 9209;
    if (!capture(L"updates-settings.png")) return 9210;
    { // The desktop window: the accent icon first on the top bar, its tooltip the row's.
        Launcher desk;
        desk.hwnd_ = window; desk.execute_ = fakeExecute;
        desk.settings_.launch_animation = false; desk.settings_.tour_done = true; desk.settings_.glance = desk.settings_.companion = false;
        desk.overlay_backend_.foreground = [window] { return window; };
        if (!desk.renderer_.initialize(window)) return 9233;
        desk.desktop_mode_ = true; desk.audio_.setDesktop(true);
        auto games = std::make_unique<LibraryMessage>(); games->account = 1;
        games->games = {Game{9201, L"Update fixture"}};
        desk.onLibrary(std::move(games)); desk.showCategory(0);
        desk.app_version_ = L"0.1.7"; desk.update_.available = app.update_.available;
        const auto bar = desk.desktopTools();
        if (bar.empty() || bar.front() != desktop_ui::Tool::update || desk.desktopTooltip({desktop_ui::Target::tool, 0}).find(L"0.1.8") == std::wstring::npos) return 9234;
        desk.desktop_hover_ = {desktop_ui::Target::tool, 0};
        if (!captureOf(desk, L"updates-desktop.png")) return 9235;
    }
    if (const int code = asked_first(app)) return code;
    // A skipped version gets no notification; asking ("Sprawdź teraz") still says so.
    app.notifications_.clear(); app.update_.announced.clear(); app.update_.available.reset();
    app.settings_.update_skipped = L"0.1.8";
    app.checkForUpdate(false);
    if (!pump(settled) || !app.updateAvailable() || !app.notifications_.empty()) return 9211;
    app.update_.announced.clear();
    app.checkForUpdate(true);
    if (!pump(settled) || app.notifications_.size() != 1) return 9212;
    app.settings_.update_skipped.clear(); app.notifications_.clear();

    // Not under a game: opens the blocking-apps prompt listing every running game with Close / Exclude / Cancel.
    Game game{9201, L"Update fixture"};
    Game idle{9202, L"Idle fixture"};
    app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
    app.trackSession(gameKey(game), game, {});
    app.game_sessions_.try_emplace(gameKey(idle), 0).first->second.observe(GameActivity::running, 1);
    app.trackSession(gameKey(idle), idle, {});
    app.updateAction(true);
    if (app.update_.phase != Phase::idle || !app.exit_prompt_ || *app.exit_prompt_ != 2 ||
        app.prompt_kind_ != Launcher::PromptKind::blocking_games || app.blocking_games_.size() != 2) return 9213;
    if (!capture(L"update-blocking-games.png")) return 9230;
    // Cancel leaves the update idle and the games running.
    app.exitPromptAccept();
    if (app.exit_prompt_ || app.update_.phase != Phase::idle || app.blockingGames().size() != 2) return 9231;
    // A phantom/stale running session with no live process (neither readable nor protected anti-cheat)
    // must be cleared on Play (switchToGame returns false) and on Close (unblocking the update).
    {
        Game phantom_play{9203, L"Phantom play fixture"};
        Game phantom_close{9204, L"Phantom close fixture"};
        Launcher stale; stale.hwnd_ = window; stale.execute_ = fakeExecute;
        stale.quick_resume_.find = [](const Game&) { return std::vector<GameProcess>{}; };
        stale.quick_resume_.protected_alive = [](const Game&) { return false; };
        stale.game_sessions_.try_emplace(gameKey(phantom_play), 0).first->second.observe(GameActivity::running, 1);
        stale.trackSession(gameKey(phantom_play), phantom_play, {});
        stale.game_sessions_.try_emplace(gameKey(phantom_close), 0).first->second.observe(GameActivity::running, 1);
        stale.trackSession(gameKey(phantom_close), phantom_close, {});
        if (stale.switchToGame(phantom_play) || stale.game_sessions_.contains(gameKey(phantom_play))) return 9233;
        stale.closeGame(phantom_close);
        if (stale.game_sessions_.contains(gameKey(phantom_close)) || !stale.blockingGames().empty()) return 9234;
    }
    // "Close all & continue": closes every blocking process and starts the update immediately.
    int closed_batches = 0;
    app.quick_resume_.find = [](const Game&) { return std::vector<GameProcess>{{4242, 1}}; };
    app.quick_resume_.terminate = [&](const std::vector<GameProcess>&) { ++closed_batches; return process_freeze::Result::ok; };
    app.updateAction(true);
    if (!app.exit_prompt_ || app.prompt_kind_ != Launcher::PromptKind::blocking_games) return 9232;
    damaged = true;
    app.exit_prompt_ = 0; // Zamknij wszystkie i kontynuuj.
    app.exitPromptAccept();
    if (closed_batches != 2 || !app.blockingGames().empty() || app.update_.phase != Phase::downloading || app.updateFraction() < 0) return 9214;
    if (!pump(settled) || app.update_.phase != Phase::failed || app.update_.error.empty() || !restarted.empty()) return 9215;
    { std::ifstream in(app_dir / L"launchme.exe", std::ios::binary); std::string text((std::istreambuf_iterator<char>(in)), {}); if (text != "old exe") return 9216; }
    app.buildSettingsRows();
    if (!row() || row()->value != L"Spróbuj ponownie") return 9217;
    // The new EXE does not start: the old files come back.
    damaged = false; restart_works = false; app.notifications_.clear();
    app.updateAction(true);
    if (!pump(settled) || app.update_.phase != Phase::failed || restarted.size() != 1) return 9218;
    { std::ifstream in(app_dir / L"launchme.exe", std::ios::binary); std::string text((std::istreambuf_iterator<char>(in)), {}); if (text != "old exe") return 9219; }
    if (std::filesystem::exists(app_dir / L"plugin-packages" / L"launchme.howlongtobeat.zip") || std::filesystem::exists(userConfigDirectory() / L"whats-new.txt")) return 9220;
    // One click: downloaded, checked, swapped in, the new EXE started, this one closing.
    restart_works = true; restarted.clear();
    app.updateAction(true);
    if (!pump(settled) || app.update_.phase != Phase::installing || restarted.size() != 1 || restarted.front() != app_dir / L"launchme.exe" || !app.closing_) return 9221;
    {
        std::ifstream in(app_dir / L"launchme.exe", std::ios::binary); std::string text((std::istreambuf_iterator<char>(in)), {});
        std::ifstream old(app_dir / (std::wstring(L"launchme.exe") + updater::old_suffix), std::ios::binary); std::string before((std::istreambuf_iterator<char>(old)), {});
        std::ifstream store(app_dir / L"plugin-packages" / L"launchme.store.zip", std::ios::binary); std::string kept((std::istreambuf_iterator<char>(store)), {});
        if (text != "new exe" || before != "old exe" || kept != "private") return 9222;
    }
    if (!std::filesystem::exists(userConfigDirectory() / L"whats-new.txt")) return 9223;

    // The new version's first start: the old files go, Co nowego once, over everything else.
    Launcher next;
    next.hwnd_ = window; next.execute_ = fakeExecute;
    next.settings_.launch_animation = false;
    next.overlay_backend_.foreground = [window] { return window; };
    if (!next.renderer_.initialize(window)) return 9224;
    auto again = std::make_unique<LibraryMessage>(); again->account = 1;
    again->games = {Game{9201, L"Update fixture"}};
    next.onLibrary(std::move(again)); next.showCategory(0);
    next.app_version_ = L"0.1.8";
    next.update_app_dir_ = app_dir;
    next.initializeUpdates();
    if (std::filesystem::exists(app_dir / (std::wstring(L"launchme.exe") + updater::old_suffix)) || std::filesystem::exists(app_dir / updater::work_folder)) return 9225;
    if (!next.whatsNewOpen() || next.topModal() != Modal::whats_new || next.whats_new_.version != L"0.1.8" ||
        next.whats_new_.notes.sections.size() != 1 || next.whats_new_.notes.sections[0].items.front().text.find(L"Achievement card") != 0) return 9226;
    if (std::filesystem::exists(userConfigDirectory() / L"whats-new.txt")) return 9227; // Once.
    for (int i = 0; i < 40; ++i) next.whats_new_.notes.sections.front().items.push_back({L"Another change in this version, line " + std::to_wstring(i)}); // Long enough to scroll.
    next.paint();
    next.whatsNewKey(VK_DOWN);
    if (next.whats_new_.content <= 0) return 9232;
    if (next.whats_new_.scroll <= 0) return 9228;
    if (!captureOf(next, L"updates-whats-new.png")) return 9229;
    {
        const auto view = next.renderer_.viewport();
        const auto ok = update_ui::WhatsNewLayout{view.width, view.height}.ok();
        next.click((ok.left + ok.right) * 0.5f * view.scale, (ok.top + ok.bottom) * 0.5f * view.scale, false);
    }
    if (next.whatsNewOpen() || next.topModal() != Modal::none) return 9230;
    // A file another version wrote is not this version's news.
    atomic_file::write(userConfigDirectory() / L"whats-new.txt", std::string("0.1.9\nlater"));
    Launcher third;
    third.hwnd_ = window; third.app_version_ = L"0.1.8"; third.update_app_dir_ = app_dir;
    third.initializeUpdates();
    if (third.whatsNewOpen() || std::filesystem::exists(userConfigDirectory() / L"whats-new.txt")) return 9231;
    std::filesystem::remove_all(root, ignored);
    return 0;
}
