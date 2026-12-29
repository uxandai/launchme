// Settings → Tryb gry: how Launchme starts, the pages behind its tiles, and what happens to suspended games
// (src/app/suspended_games.cpp): moved to the disk, left or resumed when Launchme closes, their memory in Przełącz grę.
int LauncherUiTest::gamingMode(HWND window) {
    using namespace settings_ui;
    wchar_t folder[4096]{};
    const bool captures = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096) > 0;
    constexpr uint64_t gb = 1ull << 30;
    for (const bool desktop : {false, true}) {
        Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
        if (!app.renderer_.initialize(window)) return 35200;
        const Game older{101, L"Older game"}, newer{102, L"Newer game"};
        auto library = std::make_unique<LibraryMessage>(); library->account = 1; library->games = {older, newer, Game{620, L"Portal 2"}};
        app.onLibrary(std::move(library));
        app.setDesktopMode(desktop);
        app.settings_.exit_animation = false;
        const auto shot = [&](const std::wstring& name) {
            if (!captures) return true;
            app.notifications_.clear();
            return app.renderer_.captureForTest(std::filesystem::path(folder) / (L"gaming-" + name + (desktop ? L"-desktop.png" : L"-tv.png")), [&] { app.paint(); });
        };
        const auto row = [&](Id id) -> const Row* {
            const auto found = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& one) { return one.id == id; });
            return found == app.settings_rows_.end() ? nullptr : &*found;
        };
        const auto open = [&](std::optional<Page> page) {
            app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(Category::gaming));
            if (page) app.openSettingsPage(*page); else app.buildSettingsRows();
        };
        // Right below the library; its first row is the two faces, for the next start: the one now stays.
        if (static_cast<int>(Category::gaming) != static_cast<int>(Category::library) + 1) return 35201;
        open({});
        if (app.settings_rows_.empty() || app.settings_rows_[0].id != Id::launch_tv_mode || app.settings_rows_[0].choices.size() != 2 || !row(Id::autostart)) return 35202;
        for (const int option : {1, 0, 1}) {
            app.settingsPicture(Id::launch_tv_mode, option);
            if (app.settings_.launch_tv_mode != (option == 0) || app.desktop_mode_ != desktop) return 35203;
        }
        app.buildSettingsRows();
        if (!shot(L"root")) return 35204;
        const auto leads = [&] { return std::any_of(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& one) { return one.page == Page::overlay; }); };
        const bool overlay = std::exchange(app.settings_.guide_overlay, false);
        open({});
        if (leads()) return 35208; // The overlay's options only with the overlay.
        app.settings_.guide_overlay = true;
        open({});
#ifdef _WIN32
        if (!leads()) return 35209;
#endif
        for (const auto& [page, name] : {std::pair{Page::controllers, L"controllers"}, {Page::overlay, L"overlay"}, {Page::while_playing, L"while-playing"}, {Page::quick_resume, L"quick-resume"}}) {
#ifndef _WIN32
            if (page == Page::overlay) continue; // Windows only.
#endif
            open(page);
            if (app.settings_rows_.empty() || !app.settings_state_.at(page)) return 35205;
            if (!shot(name)) return 35206;
        }
        app.settings_.guide_overlay = overlay;
        open({});
        const bool home = app.settings_.guide_home;
        app.settingsToggle(*row(Id::guide_home));
        if (app.settings_.guide_home == home) return 35207;

        // Two suspended games, 3 and 5 GB; with 6 GB to stay in RAM only the one suspended first moves to the disk.
        std::vector<uint32_t> moved;
        int resumed = 0;
        app.quick_resume_.memory = [&](const std::vector<GameProcess>& game) { return game.empty() ? 0 : game[0].pid == 1010 ? 3 * gb : 5 * gb; };
        app.quick_resume_.trim = [&](const std::vector<GameProcess>& game) { moved.push_back(game.at(0).pid); return true; };
        app.quick_resume_.resume = [&](const std::vector<GameProcess>&) { ++resumed; return process_freeze::Result::ok; };
        app.quick_resume_.alive = [](const std::vector<GameProcess>&) { return true; };
        app.quick_resume_.save = [](const std::filesystem::path&, const std::vector<FrozenGame>&) { return true; };
        const auto suspend = [&] {
            app.game_sessions_.clear();
            for (const auto& [game, pid] : {std::pair{older, 1010u}, {newer, 1020u}}) {
                app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
                app.trackSession(gameKey(game), game, {});
                app.game_sessions_.at(gameKey(game)).freeze({GameProcess{pid, 1}});
            }
            app.suspended_order_ = {gameKey(older), gameKey(newer)};
        };
        suspend();
        app.settings_.quick_resume = true;
#ifdef _WIN32
        app.settings_.suspended_to_disk = false; app.settings_.suspended_ram_gb = 8;
        open(Page::quick_resume);
        if (row(Id::suspended_ram_gb) || !row(Id::suspended_to_disk)) return 35208;
        app.settingsToggle(*row(Id::suspended_to_disk));
        if (!app.settings_.suspended_to_disk || !moved.empty()) return 35209; // 8 GB are exactly what both hold.
        open(Page::quick_resume);
        if (!row(Id::suspended_ram_gb) || !row(Id::page_file) || row(Id::suspended_ram_gb)->choices.size() != suspended_ram_sizes.size()) return 35210;
        app.settings_state_.choice = 1; // 4 GB: the older one goes, then still 5 GB: both.
        app.settingsChoose(*row(Id::suspended_ram_gb));
        if (app.settings_.suspended_ram_gb != 4 || moved != std::vector<uint32_t>{1010, 1020}) return 35211;
        if (!shot(L"quick-resume-disk")) return 35212;
        app.game_memory_[gameKey(older)] = {3 * gb, 2 * gb};
        if (const auto text = app.gameMemoryText(gameKey(older)); text.find(L" RAM") == std::wstring::npos || text.find(L" VRAM") == std::wstring::npos || !app.gameMemoryText("none").empty()) return 35213;
#endif
        // Closing Launchme: it asks; leaves them suspended; or resumes them first.
        for (const int choice : {0, 1, 2}) {
            suspend(); resumed = 0;
            open(Page::quick_resume);
            app.settings_state_.choice = choice;
            app.settingsChoose(*row(Id::suspended_on_exit));
            if (app.settings_.suspended_on_exit != choice) return 35214;
            app.closing_ = app.close_ready_ = false;
            if (!app.requestClose()) return 35215;
            if (app.exitPromptOpen() != (choice == 0) || app.closing() == (choice == 0) || resumed != (choice == 2 ? 2 : 0)) return 35216;
            app.exit_prompt_.reset();
            MSG close{}; while (PeekMessageW(&close, window, WM_CLOSE, WM_CLOSE, PM_REMOVE)) {}
        }
        app.closing_ = app.close_ready_ = false;
        app.game_sessions_.clear();
    }
    return 0;
}
