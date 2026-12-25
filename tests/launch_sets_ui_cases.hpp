// Właściwości gry → Uruchamianie → Wersje: one Steam game kept as three ways of the player's own names (the same
// program with other options, a program of its own), W co gramy? before every start, and what each one starts.
// Then a window's fade: the last frame over the next one. Captures: launch-sets-*.png, motion-*.png.
int LauncherUiTest::launchSets(HWND window) {
    using namespace library_manager_ui;
    using custom_game_ui::Link;
    static std::vector<GameAction> started;
    started.clear();
    Launcher app;
    app.hwnd_ = window; app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { started.push_back(action); return 33; };
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.settings_.steam_silent_launch = false;
    app.boundary_feedback_ = [] {};
    app.steam_executable_ = [] { return std::filesystem::path(fixturePath(L"C:\\Steam\\steam.exe")); };
    if (!app.renderer_.initialize(window)) return 11500;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        if (!count || count >= 4096) { app.paint(); return true; }
        std::filesystem::create_directories(folder);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto root = userConfigDirectory() / L"launch-sets";
    std::filesystem::create_directories(root);
    const auto modded = root / L"SparkingZERO-Mods.exe";
    std::ofstream(modded) << "x";
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    Game game{1790600, L"DRAGON BALL: Sparking! ZERO"}; game.kind = GameKind::steam; game.installed = true;
    library->games.push_back(game);
    app.onLibrary(std::move(library));
    const auto key = gameKey(game);
    auto& ui = app.library_dialog_;
    const auto type = [&](const wchar_t* text) { for (; *text; ++text) app.collectionDialogEdit(*text); };
    const auto press = [&](WPARAM k) { app.libraryDialogKey(k, false); };

    // Without any: Graj starts the game as it always did.
    app.launchGame(game);
    if (app.libraryDialogOpen() || !app.pending_launch_) return 11501;
    app.finishLaunch();
    if (started.size() != 1 || (started[0].target + started[0].arguments).find(L"steam://rungameid/1790600") == std::wstring::npos) return 11502;
    app.game_sessions_.clear(); app.launched_here_.clear();

    // The row is the first on Uruchamianie; the game's own options are what a new way begins with.
    app.library_state_.launch_arguments[key] = L"-novid";
    app.openLaunchEditor(game, custom_game_ui::Tab::launch);
    const auto links = app.custom_editor_.links();
    if (links.empty() || links.front() != Link::versions) return 11503;
    if (!capture(L"launch-sets-properties.png")) return 11504;
    app.customEditorLink(0);
    if (!app.libraryDialogOpen() || ui.page != Page::sets || app.customEditorOpen() || ui.focus != 1) return 11505;
    if (!capture(L"launch-sets-empty.png")) return 11506;
    press(VK_RETURN); // Dodaj wersję: its name at once.
    if (ui.sets.sets.size() != 1 || ui.set != 1 || ui.focus != -2 || ui.sets.sets[0].options != L"-novid") return 11507;
    type(L"Mody");
    press(VK_DOWN); // On its options.
    if (ui.sets.sets[0].name != L"Mody" || ui.focus != focus_options) return 11508;
    type(L" -fileopenlog"); // Typing goes on where the options end.
    if (ui.sets.sets[0].options != L"-novid -fileopenlog") return 11509;
    press(VK_RETURN); press(VK_LEFT);
    if (ui.focus != 1) return 11510;
    press(VK_DOWN); press(VK_RETURN); type(L"Mody na DX11");
    app.pick_path_ = [](HWND, bool, const std::filesystem::path&) { return userConfigDirectory() / L"launch-sets" / L"SparkingZERO-Mods.exe"; };
    ui.focus = focus_program; press(VK_RETURN);
    if (ui.sets.sets.size() != 2 || ui.sets.sets[1].program != modded.wstring()) return 11511;
    ui.focus = 0; press(VK_UP); press(VK_DOWN); press(VK_RIGHT); press(VK_RETURN); type(L"Online"); press(VK_RETURN);
    if (ui.set != 0 || ui.sets.original != L"Online") return 11512;
    app.libraryDialogKey(VK_LEFT, false); press(VK_DOWN); press(VK_DOWN);
    if (!capture(L"launch-sets-tv.png")) return 11513;
    app.desktop_mode_ = true;
    if (!capture(L"launch-sets-desktop.png")) return 11514;
    app.desktop_mode_ = false;
    // Back with something typed asks once; a way without a name is not kept.
    press(VK_ESCAPE);
    if (!app.libraryDialogOpen() || ui.error.empty()) return 11515;
    press(VK_UP); press(VK_DOWN); press(VK_DOWN); press(VK_RETURN); // One more, unnamed.
    ui.focus = focus_save; press(VK_RETURN);
    if (!app.libraryDialogOpen() || ui.set != 3 || app.library_state_.game_sets.contains(key)) return 11516;
    ui.focus = focus_delete; press(VK_RETURN);
    ui.focus = focus_save; press(VK_RETURN);
    if (app.libraryDialogOpen() || !app.customEditorOpen()) return 11517; // Back in the properties.
    if (app.library_state_.game_sets.at(key).sets.size() != 2 || app.custom_editor_.sets_text.find(L"Mody na DX11") == std::wstring::npos) return 11518;
    app.closeCustomEditor();

    // W co gramy?: every time, on the one started last.
    const auto pick = [&](int index) {
        started.clear();
        app.game_sessions_.clear(); app.launched_here_.clear();
        app.launchGame(game);
        if (!app.libraryDialogOpen() || ui.page != Page::pick_set || ui.rows.size() != 3 || app.pending_launch_) return false;
        ui.focus = index; press(VK_RETURN);
        if (app.libraryDialogOpen() || !app.pending_launch_) return false;
        app.finishLaunch();
        return started.size() == 1;
    };
    app.launchGame(game);
    if (!app.libraryDialogOpen() || ui.focus != 0 || ui.rows[0].title != L"Online" || ui.rows[1].title != L"Mody") return 11519;
    if (!capture(L"launch-sets-pick-tv.png")) return 11520;
    app.desktop_mode_ = true;
    if (!capture(L"launch-sets-pick-desktop.png")) return 11521;
    app.desktop_mode_ = false;
    press(VK_ESCAPE);
    if (app.libraryDialogOpen() || app.pending_launch_) return 11522; // Not picked: nothing starts.
    const auto carries = [&](const wchar_t* options) { // Through steam.exe -applaunch, or Steam's own link on a Mac.
        return started[0].arguments.ends_with(options) || started[0].target.find(L"steam://run/1790600//") == 0;
    };
    if (!pick(1) || !carries(L"-novid -fileopenlog")) return 11523;
    if (!pick(0) || !carries(L"-novid")) return 11524;
    if (!pick(2) || started[0].target != modded.wstring() || started[0].arguments != L"-novid" || started[0].working_directory != root) return 11525;
    app.game_sessions_.clear(); app.launched_here_.clear();
    app.launchGame(game);
    if (ui.focus != 2 || ui.rows[2].tag.empty()) return 11526;
    press(VK_ESCAPE);
    std::filesystem::remove(modded); // Its program gone: said so, nothing starts.
    started.clear();
    app.launchGame(game); ui.focus = 2; press(VK_RETURN);
    if (app.pending_launch_ || !started.empty()) return 11527;

    // Closed, the question fades: the last frame lies over the next ones, then goes. No input waits for it.
    app.screen_motion_for_test_ = true;
    app.renderer_.frame_fade_for_test = true;
    app.launchGame(game);
    app.paint(); app.paint();
    if (!app.libraryDialogOpen() || app.renderer_.frameFadingForTest()) return 11528;
    press(VK_ESCAPE);
    app.renderer_.fade_at_for_test = 0.4f;
    app.paint();
    if (!app.renderer_.frameFadingForTest() || FAILED(app.renderer_.draw_result_for_test)) return 11529;
#ifndef _WIN32 // A capture draws on another device there.
    {
        const auto last = app.renderer_.fadingFrameForTest();
        wchar_t folder[4096]{};
        if (const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096); count && count < 4096 &&
            !app.renderer_.captureForTest(std::filesystem::path(folder) / L"motion-window-closing.png", [&] { app.renderer_.fadingFrameForTest() = last; app.paint(); })) return 11530;
        app.renderer_.fadingFrameForTest() = last;
    }
#endif
    app.renderer_.fade_at_for_test = -1;
    Sleep(150);
    app.paint();
    if (app.renderer_.frameFadingForTest() || FAILED(app.renderer_.draw_result_for_test)) return 11531;
    // Another category: its tiles start 32 px away and end where they stand, whatever a click meets meanwhile.
    if (app.categories_.size() > 1 && !app.cards_.empty()) {
        app.settings_.home_layout = AppSettings::HomeLayout::shelves;
        app.showCategory(0); app.slide_age_ = 1;
        app.showCategory(1);
        const auto shift = app.slideShift();
        if (std::abs(shift.first - 32) > 0.5f || shift.second != 0) return 11532;
        const float x = app.cards_[0].x;
        app.paint();
        if (std::abs(app.cards_[0].x - x) > 0.01f) return 11533;
        for (int step = 0; step < 8; ++step) { app.last_frame_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(40); app.tick(); }
        if (app.slideShift().first != 0) return 11534;
    }
    app.settings_.screen_transitions = false;
    app.showCategory(0);
    if (app.slideShift().first != 0 || app.fadesWanted()) return 11535;
    app.renderer_.frame_fade_for_test = false;
    return 0;
}
