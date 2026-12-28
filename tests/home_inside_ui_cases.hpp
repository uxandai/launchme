// Included after LauncherUiTest: "Otwieraj kolekcje na ekranie głównym" (src/app/home_inside.cpp) on the layouts with rows,
// and the battery and Wi-Fi among the hints (src/app/device_status.cpp). Captures: inside-*.png, status-*.png.
int LauncherUiTest::homeInside(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 27000;
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.device_status_fixed_ = true;
    const auto settle = [&] { for (int i = 0; i < 50; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const auto capture = [&](const std::wstring& name) {
        settle(); app.notifications_.clear();
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(); return SUCCEEDED(app.renderer_.draw_result_for_test); }
        return app.renderer_.captureForTest(std::filesystem::path(folder) / (name + L".png"), [&] { app.paint(); });
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (uint32_t i = 0; i < 8; ++i) {
        Game game{27100 + i, L"Home game " + std::to_wstring(i)};
        game.last_played = 100 + i; game.installed = true;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    static constexpr const wchar_t* consoles[] = {L"PS2", L"Wii U"};
    for (uint32_t i = 0; i < 34; ++i) { // 30 for the PS2: more than the row takes; 4 for the Wii U.
        Game rom{0x90027000u + i, (i < 30 ? L"Disc game " : L"Pad game ") + std::to_wstring(i)};
        rom.kind = GameKind::nonsteam; rom.platform = consoles[i < 30 ? 0 : 1]; rom.installed = true; rom.last_played = i == 7 ? 900 : 0;
        app.shortcut_library_.push_back(std::move(rom));
    }
    using Layout = AppSettings::HomeLayout;
    const auto emulation = [&]() -> size_t {
        for (size_t i = 0; i < app.categories_.size(); ++i) if (app.categories_[i].id == "emulation") return i;
        return 0;
    };
    const auto focusTile = [&](std::wstring_view platform) { // The console's tile, as the layout holds it.
        if (!app.flixActive() && !app.metroActive()) app.showCategory(emulation());
        for (size_t i = 0; i < app.cards_.size(); ++i)
            if (app.cards_[i].game.kind == GameKind::platform && app.cards_[i].game.platform == platform) {
                if (app.flixActive()) app.flixFocusCard(i); else app.focusCard(i, false);
                return app.selected_ == i;
            }
        return false;
    };
    int step = 27010;
    for (const auto& [layout, name] : {std::pair{Layout::shelves, L"mist"}, std::pair{Layout::flix, L"flix"}, std::pair{Layout::psfive, L"psfive"},
                                       std::pair{Layout::metro, L"metro"}, std::pair{Layout::strips, L"strips"}}) {
        app.settings_.home_layout = layout;
        app.settings_.home_inside = false;
        app.buildShelves(); app.showCategory(0); settle();
        if (!focusTile(L"PS2")) return step;
        const auto title = app.categories_[emulation()].title;
        const auto tiles = app.categories_[emulation()].games.size();
        app.openPlatform(L"PS2"); // Off, as it comes: the library.
        if (app.screen_ != ScreenMode::library || app.homeInsideOpen()) return step + 1;
        app.back(); settle();
        app.settings_.home_inside = true;
        if (!focusTile(L"PS2")) return step + 2;
        app.accept(); settle();
        if (app.screen_ != ScreenMode::shelves || !app.homeInsideOpen()) return step + 3;
        const auto& row = app.categories_[emulation()];
        // Back, 24 games with the last played one first, the way to the library; the focus on the first game.
        if (row.games.size() != 26 || row.games.front().kind != GameKind::back || row.games.back().kind != GameKind::platform || row.games[1].name != L"Disc game 7" ||
            app.cards_[app.selected_].game.name != L"Disc game 7" || row.title == title) return step + 4;
        if (app.metroActive() && app.metro_pages_[app.metro_page_].category != emulation()) return step + 13; // Not the same game on the start page.
        if (!capture(std::wstring(L"inside-") + name)) return step + 5;
        app.buildShelves(); app.rebuildCards(); settle(); // A library refresh meanwhile.
        if (!app.homeInsideOpen() || app.categories_[emulation()].games.size() != 26) return step + 6;
        app.back(); settle(); // B: the consoles again, on the tile.
        if (app.homeInsideOpen() || app.screen_ != ScreenMode::shelves || app.categories_[emulation()].games.size() != tiles || app.categories_[emulation()].title != title ||
            app.cards_[app.selected_].game.kind != GameKind::platform || app.cards_[app.selected_].game.platform != L"PS2") return step + 7;
        // The last tile is the whole library, and Back from there returns to the list.
        if (!focusTile(L"Wii U")) return step + 8;
        app.accept(); settle();
        if (app.categories_[emulation()].games.size() != 6 || !focusTile(L"Wii U")) return step + 9;
        app.accept();
        if (app.screen_ != ScreenMode::library || app.library_console_ != L"Wii U") return step + 10;
        app.back(); settle();
        if (app.screen_ != ScreenMode::shelves || !app.homeInsideOpen()) return step + 11;
        app.back(); settle();
        if (app.homeInsideOpen()) return step + 12;
        step += 20;
    }
    // ---- Battery and Wi-Fi ----
    app.settings_.home_layout = Layout::shelves; app.buildShelves(); app.showCategory(0); settle();
    const auto hints = [&] { ViewContext context; app.inputHints(context); return context.hints; };
    auto now = hints();
    if (std::any_of(now.begin(), now.end(), [](const InputHint& hint) { return hint.button == HintButton::battery || hint.button == HintButton::wifi; })) return 27200;
    app.device_battery_ = BatteryStatus{}; app.device_battery_->percent = 82; app.device_wifi_ = 55;
    now = hints();
    if (now.size() < 2 || now[0].button != HintButton::wifi || now[0].disabled || now[1].button != HintButton::battery || now[1].label != L"82%") return 27201;
    if (!capture(L"status-battery")) return 27202;
    app.device_battery_->percent = 9; app.device_wifi_.reset();
    if (!hints()[0].disabled || !capture(L"status-low")) return 27203;
    app.device_battery_->percent = 40; app.device_battery_->charging = true; app.device_wifi_ = 90;
    app.settings_.input_hints = false; // They stay without the hints.
    if (hints().size() != 2 || !capture(L"status-charging")) return 27204;
    app.settings_.show_wifi = false;
    if (hints().size() != 1) return 27205;
    app.settings_.show_battery = false;
    if (!hints().empty() || app.deviceStatusWanted()) return 27206;
    app.settings_.show_battery = app.settings_.show_wifi = true;
    app.openLibrary();
    now = hints();
    if (!now.empty()) return 27207; // The home screen only.
    return 0;
}
