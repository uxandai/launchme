// A game in exclusive fullscreen (the notice, the repair and the way back) and Lossless Scaling (its row over the game,
// its switch in the game's properties). The registry, the program, the game and the keys are fakes: nothing real is
// written, started or pressed.
int LauncherUiTest::gameHelp([[maybe_unused]] HWND window) {
#ifdef _WIN32
    using drawer_page::Id;
    using fullscreen_compat::Answer;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 97600;
    app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.guide_overlay = true; app.settings_.panel_combined = true;
    auto library = std::make_unique<LibraryMessage>();
    Game game{5200, L"Fullscreen fixture"}, plain{5300, L"Stara gra"};
    game.installed = plain.installed = true;
    game.install_directory = LR"(C:\Fixture\Full)"; plain.install_directory = LR"(C:\Fixture\Plain)";
    library->games = {game, plain}; app.onLibrary(std::move(library));
    app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
    app.trackSession(gameKey(game), game, {});

    const auto capture = [&](const wchar_t* name, bool overlay = false) {
        wchar_t folder[4096]{}; const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(overlay); return true; }
        std::filesystem::create_directories(folder);
        auto& renderer = overlay ? app.game_overlay_->renderer() : app.renderer_;
        return renderer.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(overlay); });
    };
    const auto pump = [&] {
        MSG m{}; while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
            app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
    };
    const auto wait = [&](const auto& ready) {
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) { pump(); if (ready()) return true; Sleep(5); }
        return false;
    };

    const std::wstring program = L"C:\\Fixture\\Full\\Game.exe", value = L"~ RUNASADMIN DISABLEDXMAXIMIZEDWINDOWEDMODE";
    std::map<std::wstring, std::wstring> registry{{program, value}};
    app.fullscreen_games_.layers = {[&](const std::wstring& path) { const auto at = registry.find(path); return at == registry.end() ? std::optional<std::wstring>{} : at->second; },
                                    [&](const std::wstring& path, const std::optional<std::wstring>& now) { if (now) registry[path] = *now; else registry.erase(path); return true; }};
    const GameWindow target{reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x1234)), {1234, 42}, gameKey(game)};
    GameOverlayMonitor::Snapshot snapshot{target, {game_fps::Status::ready, 117, 83}, 1};
    std::atomic<HWND> foreground = target.window;
    bool watched = false;
    app.foreground_ = [&](HWND) { return watched; };
    app.overlay_backend_.valid = [&](const GameWindow&) { return true; };
    app.overlay_backend_.foreground = [&] { return foreground.load(); };
    app.overlay_backend_.read = [&] { return snapshot; };
    app.overlay_backend_.focus = [&](HWND to) { foreground = to; };
    app.overlay_backend_.program = [&](const GameWindow& one) { return one.key == gameKey(game) ? program : std::wstring(L"C:\\Fixture\\Plain\\Old.exe"); };
    app.overlay_backend_.show = [&](OverlayWindow& overlay, const RECT&) {
        SetWindowPos(overlay.handle(), nullptr, 0, 0, 1600, 900, SWP_NOACTIVATE | SWP_NOZORDER); // Remains hidden.
        foreground = overlay.handle();
        return true;
    };
    const auto look = [&](Answer answer) { snapshot.exclusive = answer; ++snapshot.revision; app.next_overlay_poll_ = 0; app.pollGameOverlay(); };
    const auto animate = [&] { for (int frame = 0; frame < 40 && app.gameOverlayOpen(); ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16); };
    const auto rowOf = [&](Id id) {
        for (size_t i = 0; i < app.drawer_page_.rows.size(); ++i) if (app.drawer_page_.rows[i].id == id) return static_cast<int>(i);
        return -1;
    };
    const auto press = [&](Id id) { app.drawer_page_.focus = rowOf(id); app.overlayKey(VK_RETURN); };

    // ---- Over the game: its page says it, and repairs it only after a second press ----
    look(Answer::no);
    if (!app.fullscreenSeen(target.key) || app.fullscreenSeen(target.key)->exclusive) return 97601;
    if (!app.openGameOverlay(target)) return 97602;
    animate();
    if (rowOf(Id::game) < 0 || rowOf(Id::fullscreen_fix) >= 0 || rowOf(Id::fullscreen_restore) >= 0 || rowOf(Id::note) >= 0) return 97603; // Fullscreen that works: not a word.
    look(Answer::yes);
    if (rowOf(Id::note) != rowOf(Id::game) + 1 || rowOf(Id::fullscreen_fix) < 0) return 97604;
    app.drawer_page_.focus = rowOf(Id::fullscreen_fix); animate();
    if (!capture(L"game-help-panel-exclusive.png", true)) return 97605;
    // Opening it over the game changed the display's mode: it stays. A change long after is another matter.
    const auto overlay = app.game_overlay_->handle();
    app.overlay_opened_at_ = GetTickCount64();
    app.overlayMessage(overlay, WM_DISPLAYCHANGE, 32, 0);
    if (!app.gameOverlayOpen() || IsWindowVisible(overlay)) return 97606;
    press(Id::fullscreen_fix);
    if (registry[program] != value || app.drawer_page_.rows[static_cast<size_t>(rowOf(Id::fullscreen_fix))].title != L"Na pewno? Naciśnij jeszcze raz") return 97607;
    press(Id::fullscreen_fix);
    if (registry[program] != L"~ RUNASADMIN" || app.settings_.fullscreen_layers[program] != value || rowOf(Id::fullscreen_fix) >= 0 || rowOf(Id::fullscreen_restore) < 0) return 97608;
    app.drawer_page_.focus = rowOf(Id::fullscreen_restore); app.notifications_.clear(); animate();
    if (!capture(L"game-help-panel-repaired.png", true)) return 97609;
    press(Id::fullscreen_restore); press(Id::fullscreen_restore);
    if (registry[program] != value || !app.settings_.fullscreen_layers.empty() || rowOf(Id::fullscreen_fix) < 0) return 97610;
    app.overlay_opened_at_ = GetTickCount64() - 60000;
    app.overlayMessage(overlay, WM_DISPLAYCHANGE, 32, 0);
    if (app.gameOverlayOpen()) return 97611;

    // ---- In the launcher, once it is in front: the question ----
    app.notifications_.clear();
    app.showFullscreenNotice();
    if (app.exitPromptOpen() || !app.notifications_.empty()) return 97612; // Behind the game: it waits.
    watched = true; foreground = window;
    app.startup_hold_ = false;
    app.showFullscreenNotice();
    if (!app.exitPromptOpen() || app.prompt_kind_ != Launcher::PromptKind::fullscreen || !app.promptHasBody()) return 97613;
    if (!capture(L"game-help-question.png")) return 97614;
    app.desktop_mode_ = true;
    if (!capture(L"game-help-question-desktop.png")) return 97615;
    app.desktop_mode_ = false;
    app.exit_prompt_ = 1; app.exitPromptAccept(); // Później: nothing is changed, and not asked again in this run.
    app.showFullscreenNotice();
    if (app.exitPromptOpen() || registry[program] != value || !app.settings_.fullscreen_told.empty()) return 97616;
    app.fullscreen_games_.told.clear(); // The next one.
    app.showFullscreenNotice();
    if (!app.exitPromptOpen()) return 97617;
    app.exitPromptAccept(); // Napraw, with "Cofnij" beside the word about it.
    if (registry[program] != L"~ RUNASADMIN" || !app.settings_.fullscreen_told.contains(gameKey(game)) || app.notifications_.empty() || !app.notifications_.back().undo) return 97618;
    for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(16); app.tick(); }
    if (!capture(L"game-help-repaired-toast.png")) return 97619;
    if (!app.undoLast() || registry[program] != value || !app.settings_.fullscreen_layers.empty()) return 97620;
    app.fullscreen_games_.told.clear();
    app.showFullscreenNotice();
    if (app.exitPromptOpen()) return 97621; // Answered for good.

    // A game that asks for exclusive fullscreen itself: nothing to repair, a word about it and only once.
    app.notifications_.clear();
    snapshot.target = GameWindow{target.window, {4321, 7}, gameKey(plain)};
    look(Answer::yes);
    app.showFullscreenNotice();
    if (app.exitPromptOpen() || app.notifications_.size() != 1 || !app.settings_.fullscreen_told.contains(gameKey(plain))) return 97622;
    for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(16); app.tick(); }
    if (!capture(L"game-help-toast.png")) return 97623;
    app.notifications_.clear(); app.fullscreen_games_.told.clear();
    app.showFullscreenNotice();
    if (!app.notifications_.empty() || registry.size() != 1) return 97624;

    // ---- Lossless Scaling ----
    snapshot.target = target; look(Answer::no);
    app.fullscreen_games_.games.clear();
    struct Fake { std::mutex mutex; int starts = 0; bool running = false; std::vector<lossless_scaling::Stroke> keys; uint64_t clock = 1000; };
    auto fake = std::make_shared<Fake>();
    auto& backend = app.lossless_.backend;
    foreground = target.window;
    if (!app.openGameOverlay(target)) return 97625;
    if (rowOf(Id::scaling) >= 0) return 97626; // Not installed: no row.
    backend.program = [] { return std::filesystem::path(L"C:\\Fixture\\LosslessScaling.exe"); };
    backend.hotkey = [] { return std::optional<lossless_scaling::Hotkey>(lossless_scaling::Hotkey{}); };
    backend.running = [fake] { std::lock_guard lock(fake->mutex); return fake->running; };
    backend.start = [fake](const std::filesystem::path&) { std::lock_guard lock(fake->mutex); ++fake->starts; fake->running = true; return true; };
    backend.held = [] { return false; };
    backend.send = [fake](const std::vector<lossless_scaling::Stroke>& list) { std::lock_guard lock(fake->mutex); fake->keys.insert(fake->keys.end(), list.begin(), list.end()); return true; };
    backend.now = [fake] { std::lock_guard lock(fake->mutex); return fake->clock; };
    backend.sleep = [fake](int ms) { { std::lock_guard lock(fake->mutex); fake->clock += static_cast<uint64_t>(ms); } Sleep(1); };
    app.losslessFind();
    if (!wait([&] { return rowOf(Id::scaling) >= 0; })) return 97627;
    app.drawer_page_.focus = rowOf(Id::scaling); animate();
    if (!capture(L"game-help-panel-scaling.png", true)) return 97628;
    press(Id::scaling);
    if (!app.lossless_.busy) return 97629;
    animate(); // Guide goes and hands the front to the game.
    if (app.gameOverlayOpen() || foreground != target.window) return 97630;
    if (!wait([&] { return !app.lossless_.busy; })) return 97631;
    { std::lock_guard lock(fake->mutex); if (fake->starts != 1 || fake->keys.size() != 6 || fake->keys[2] != lossless_scaling::Stroke{'S', true}) return 97632; fake->keys.clear(); }
    if (!app.notifications_.empty()) return 97633;
    // The game does not come back to the front: no key, and it is said.
    if (!app.openGameOverlay(target)) return 97634;
    app.overlay_backend_.focus = [](HWND) {};
    press(Id::scaling); animate();
    foreground = window;
    if (!wait([&] { return !app.lossless_.busy; })) return 97635;
    { std::lock_guard lock(fake->mutex); if (!fake->keys.empty() || fake->starts != 1) return 97636; fake->running = false; }
    if (app.notifications_.empty() || app.notifications_.back().subtitle.find(L"pierwszy plan") == std::wstring::npos) return 97637;
    app.notifications_.clear();

    // Its switch in the game's properties, kept as the others are; the program is started before the game.
    using Option = custom_game_ui::Option;
    app.friends_progress_ = 0;
    app.openLaunchEditor(game, custom_game_ui::Tab::launch);
    auto& ui = app.custom_editor_;
    const auto option = std::find_if(ui.options.begin(), ui.options.end(), [](const auto& one) { return one.kind == Option::Kind::lossless; });
    if (option == ui.options.end() || option->on) return 97638;
    app.customEditorSpot(custom_game_ui::Item::option, static_cast<int>(option - ui.options.begin()));
    app.customEditorAccept();
    if (!ui.switchOn(Option::Kind::lossless)) return 97639;
    for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"game-help-properties.png")) return 97640;
    app.customEditorSave();
    if (app.launchFlags(game) != launch_flag::lossless) return 97641;
    app.launchFlagsBegin(game, nullptr);
    if (!wait([&] { std::lock_guard lock(fake->mutex); return fake->starts == 2; })) return 97642;
    app.launchFlagsEnd(gameKey(game), L"Ended");
    app.launchFlagsBegin(game, nullptr); // It runs already: not started again.
    Sleep(50); pump();
    { std::lock_guard lock(fake->mutex); if (fake->starts != 2 || !fake->keys.empty()) return 97643; }
    app.launchFlagsEnd(gameKey(game), L"Ended");
    // Gone since: the game's choice stays as it was.
    app.lossless_.program.clear(); app.lossless_.backend = {};
    app.openLaunchEditor(game, custom_game_ui::Tab::launch);
    app.customEditorSave();
    if (app.launchFlags(game) != launch_flag::lossless) return 97644;
#endif
    return 0;
}
