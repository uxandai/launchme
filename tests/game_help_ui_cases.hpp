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
    const auto press = [&](Id id) { app.panel_.rail = app.panel_.recent = -1; app.drawer_page_.focus = rowOf(id); app.overlayKey(VK_RETURN); };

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

    // ---- A game that minimizes itself without the focus: brought back, and the overlay stays over it without ----
    {
        struct Held final : game_pause::Pause {
            explicit Held(int& count) : count_(count) { ++count_; }
            ~Held() override { --count_; }
            void padHeld(bool) override {}
            bool holding() const override { return true; }
            int& count_;
        };
        struct Keys final : overlay_keyboard::Capture {
            Keys(bool& open, bool& down) : open_(open), down_(down) { open_ = true; }
            void close() override { open_ = false; }
            bool idle() const override { return !down_; }
            bool &open_, &down_;
        };
        bool minimized = false, keys = false, down = false, in_front = false;
        int held = 0, returned = 0;
        const auto show = app.overlay_backend_.show;
        const auto focus = app.overlay_backend_.focus;
        app.overlay_backend_.show = [&](OverlayWindow& shown, const RECT& rect) {
            if (shown.quiet()) { SetWindowPos(shown.handle(), nullptr, 0, 0, 1600, 900, SWP_NOACTIVATE | SWP_NOZORDER); return true; }
            minimized = true; // It loses the focus.
            return show(shown, rect);
        };
        app.overlay_backend_.minimized = [&](const GameWindow&) { return minimized; };
        app.overlay_backend_.focus = [&](HWND to) { if (to == target.window && std::exchange(minimized, false)) ++returned; foreground = to; };
        app.overlay_backend_.pause = [&](game_pause::Request request) { in_front = request.in_front; return std::make_unique<Held>(held); };
        app.overlay_backend_.keys = [&](HWND, HWND game_window, overlay_keyboard::Chord chord) -> std::unique_ptr<overlay_keyboard::Capture> {
            return game_window == target.window && chord.shift && chord.code == VK_TAB ? std::make_unique<Keys>(keys, down) : nullptr;
        };
        foreground = target.window;
        look(Answer::no);
        if (!app.openGameOverlay(target) || !minimized || held) return 97650;
        animate();
        if (!app.gameOverlayOpen() || minimized || returned != 1 || foreground != target.window || !app.overlay_quiet_ || !keys) return 97651;
        if (!app.settings_.overlay_keeps_focus.contains(target.key)) return 97652;
        animate(); // Drawn again: now it is held, although nobody asked for that in the settings.
        if (held != 1 || !in_front || app.settings_.overlay_pauses_game) return 97653;
        app.next_overlay_poll_ = 0; app.pollGameOverlay();
        if (!app.gameOverlayOpen() || rowOf(Id::game) < 0) return 97654;
        if (app.overlayMessage(app.game_overlay_->handle(), WM_ACTIVATE, WA_INACTIVE, reinterpret_cast<LPARAM>(target.window)); !app.gameOverlayOpen()) return 97655;
        // Closed with a button still down: the game goes on once it is up, and the key that closed it is not the game's.
        down = true; app.controller_buttons_ = XINPUT_GAMEPAD_B;
        app.dismissGameOverlay();
        for (int frame = 0; frame < 40 && !app.overlay_motion_.hidden(); ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
        app.tickGameOverlay(app.overlay_tick_at_ + 16);
        if (!app.gameOverlayOpen() || held != 1) return 97656;
        app.controller_buttons_ = 0; app.tickGameOverlay(app.overlay_tick_at_ + 16);
        if (app.gameOverlayOpen() || held || keys || app.overlay_quiet_ || foreground != target.window || !app.overlay_keys_) return 97657;
        down = false; app.next_overlay_poll_ = 0; app.pollGameOverlay();
        if (app.overlay_keys_) return 97658;
        // From now on it never loses the focus.
        if (!app.openGameOverlay(target) || minimized || returned != 1 || !app.overlay_quiet_ || held != 1 || !keys) return 97659;
        animate(); app.dismissGameOverlay(); animate();
        if (app.gameOverlayOpen() || held || returned != 1) return 97660;
        // Any other game: as it always was.
        app.settings_.overlay_keeps_focus.clear(); app.overlay_backend_.minimized = [](const GameWindow&) { return false; };
        if (!app.openGameOverlay(target) || app.overlay_quiet_ || held || foreground != app.game_overlay_->handle()) return 97661;
        animate();
        if (!app.settings_.overlay_keeps_focus.empty()) return 97662;
        app.closeGameOverlay(true);
        app.overlay_keys_.reset(); app.overlay_backend_.pause = {}; app.overlay_backend_.keys = {};
        app.overlay_backend_.show = show; app.overlay_backend_.focus = focus;
        look(Answer::yes);
    }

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
    { // The game's properties say what it needs, and lead to it.
        using Option = custom_game_ui::Option;
        app.closeGameOverlay(true); animate(); app.friends_progress_ = 0;
        backend.program = [] { return std::filesystem::path{}; };
        app.openLaunchEditor(game, custom_game_ui::Tab::launch);
        auto& editor = app.custom_editor_;
        const auto offer = [&] {
            for (size_t i = 0; i < editor.options.size(); ++i) if (editor.options[i].kind == Option::Kind::lossless_get) return static_cast<int>(i);
            return -1;
        };
        if (!wait([&] { return offer() >= 0; })) return 97690;
        app.customEditorSpot(custom_game_ui::Item::option, offer());
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        if (!capture(L"game-help-properties-missing.png")) return 97691;
        static std::wstring opened;
        const auto execute = app.execute_;
        app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { opened = action.target; return 33; };
        app.customEditorAccept();
        app.execute_ = execute;
        if (opened != L"steam://store/993090" || !editor.open) return 97692;
        app.closeCustomEditor();
        app.friends_progress_ = 1; foreground = target.window;
        if (!app.openGameOverlay(target) || !wait([&] { return !app.lossless_.looking; })) return 97693;
        // Not installed: its switch stands there locked and says what it needs.
        app.drawerPageRepaint(); animate();
        if (rowOf(Id::scaling) < 0 || app.drawer_page_.rows[static_cast<size_t>(rowOf(Id::scaling))].enabled || !capture(L"game-help-panel-missing.png", true)) return 97700;
    }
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
    const auto indexOf = [&](Option::Kind kind) {
        for (size_t i = 0; i < ui.options.size(); ++i) if (ui.options[i].kind == kind) return static_cast<int>(i);
        return -1;
    };
    if (indexOf(Option::Kind::lossless_frames) >= 0) return 97645; // Its settings cannot be read: only the switch.
    app.customEditorAccept();
    // Its options for this game, under the switch: from its settings, and into them.
    auto file = std::make_shared<std::pair<std::mutex, std::string>>();
    file->second = "<Settings>\n  <GameProfiles>\n    <Profile>\n      <Title>Default</Title>\n      <AutoScale>false</AutoScale>\n      <ScalingType>Off</ScalingType>\n"
                   "      <LSFG3Mode1>FIXED</LSFG3Mode1>\n      <LSFG3Multiplier>2</LSFG3Multiplier>\n      <LSFG3Target>60</LSFG3Target>\n      <FrameGeneration>Off</FrameGeneration>\n"
                   "      <LSFGFlowScale>100</LSFGFlowScale>\n      <LSFGSize>BALANCED</LSFGSize>\n      <SyncMode>DEFAULT</SyncMode>\n      <MaxFrameLatency>3</MaxFrameLatency>\n"
                   "    </Profile>\n  </GameProfiles>\n</Settings>";
    backend.settings = [file]() -> std::optional<std::string> { std::lock_guard lock(file->first); return file->second; };
    backend.store = [file](const std::string& text) { std::lock_guard lock(file->first); file->second = text; return true; };
    backend.quit = [fake] { std::lock_guard lock(fake->mutex); fake->running = false; return true; };
    app.lossless_.key.clear();
    app.customEditorAccept();
    const int frames = indexOf(Option::Kind::lossless_frames), kind = indexOf(Option::Kind::lossless_scaling), automatic = indexOf(Option::Kind::lossless_auto);
    if (frames != ui.option + 1 || kind != frames + 1 || automatic != kind + 1 || ui.options[static_cast<size_t>(frames)].value != L"Wyłączone") return 97646;
    app.customEditorSpot(custom_game_ui::Item::option, frames);
    app.customEditorAccept();
    if (!ui.dropdown.open || ui.dropdown.items.size() != 10 || ui.dropdown.chosen) return 97647;
    app.customEditorDropdownChoose(6); // Up to 120.
    if (ui.options[static_cast<size_t>(frames)].value != L"LSFG 3 · do 120 FPS") return 97648;
    app.customEditorSpot(custom_game_ui::Item::option, kind); app.customEditorOptionStep(1);
    app.customEditorSpot(custom_game_ui::Item::option, automatic); app.customEditorAccept();
    if (ui.options[static_cast<size_t>(kind)].value != L"LS1" || !ui.switchOn(Option::Kind::lossless_auto) || !app.lossless_.save_at) return 97649;
    app.lossless_.save_at = 1; app.pollLossless();
    const auto saved = [&] {
        std::lock_guard lock(file->first);
        const auto now = lossless_scaling::profileOf(file->second, app.lossless_.game);
        return now && *now == lossless_scaling::Profile{"LS1", "LSFG3", true, 2, 120, true} && file->second.find("<Path>C:\\Fixture\\Full\\*</Path>") != std::string::npos;
    };
    if (!wait(saved) || app.lossless_.save_at) return 97663;
    // The graphics card's rows may have come in above meanwhile.
    const auto frameValue = [&] { const int at = indexOf(Option::Kind::lossless_frames); return at < 0 ? std::wstring{} : ui.options[static_cast<size_t>(at)].value; };
    // Off, its rows go; on again, they are as saved.
    app.customEditorSpot(custom_game_ui::Item::option, indexOf(Option::Kind::lossless)); app.customEditorAccept();
    if (indexOf(Option::Kind::lossless_frames) >= 0) return 97664;
    app.customEditorAccept();
    if (indexOf(Option::Kind::lossless_frames) != ui.option + 1 || frameValue() != L"LSFG 3 · do 120 FPS") return 97665;
    // It runs and does not close: said, and back to what it has.
    { std::lock_guard lock(fake->mutex); fake->running = true; }
    backend.quit = [] { return false; };
    app.customEditorSpot(custom_game_ui::Item::option, indexOf(Option::Kind::lossless_frames)); app.customEditorOptionStep(-1);
    app.lossless_.save_at = 1; app.pollLossless();
    if (!wait([&] { return !app.notifications_.empty(); }) || frameValue() != L"LSFG 3 · do 120 FPS") return 97666;
    if (app.notifications_.back().subtitle.find(L"Zamknij Lossless Scaling") == std::wstring::npos) return 97667;
    app.notifications_.clear();
    { std::lock_guard lock(fake->mutex); fake->running = false; }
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
    // Its library is a known one: no window and no shortcut, from the panel and with the game.
    struct Library { lossless_scaling::Seen seen; int opens = 0, scales = 0, closes = 0; lossless_scaling::EngineSettings last; };
    auto fake_dll = std::make_shared<Library>();
    lossless_scaling::Engine engine;
    engine.open = [fake_dll] { ++fake_dll->opens; fake_dll->seen.process = lossless_scaling::Seen::Process::ready; };
    engine.close = [fake_dll] { ++fake_dll->closes; fake_dll->seen = {}; };
    engine.apply = [fake_dll](const auto& settings) { fake_dll->last = settings; };
    engine.scale = [fake_dll](uintptr_t of, const auto& settings) { ++fake_dll->scales; fake_dll->last = settings; fake_dll->seen.window = of; fake_dll->seen.status = 2; fake_dll->seen.picture = true; };
    engine.seen = [fake_dll] { return fake_dll->seen; };
    app.lossless_.session = lossless_scaling::Session(engine);
    backend.version = [](const std::filesystem::path&) { return std::string("3.3.0.0"); };
    { std::lock_guard lock(fake->mutex); fake->running = false; fake->starts = 0; }
    backend.quit = [] { return true; };
    app.overlay_backend_.focus = [&](HWND to) { foreground = to; };
    foreground = target.window; app.friends_progress_ = 1;
    app.game_sessions_.try_emplace(target.key, 0).first->second.observe(GameActivity::running, 1);
    if (!app.openGameOverlay(target) || !wait([&] { return app.losslessEngine(); })) return 97670;
    app.drawerPageRepaint();
    if (rowOf(Id::scaling) < 0 || app.drawer_page_.rows[static_cast<size_t>(rowOf(Id::scaling))].kind != drawer_page::Kind::toggle || !app.drawer_page_.rows[static_cast<size_t>(rowOf(Id::scaling))].apart || rowOf(Id::lossless_frames) >= 0 || rowOf(Id::lossless_more) >= 0 || rowOf(Id::lossless_flow) >= 0) return 97671; // Hidden while the toggle is off.
    press(Id::scaling);
    if (!app.lossless_.session.wanted() || !app.gameOverlayOpen() || rowOf(Id::lossless_frames) != rowOf(Id::scaling) + 1) return 97672;
    if (app.drawer_page_.rows[static_cast<size_t>(rowOf(Id::lossless_frames))].text != L"LSFG 3 · do 120 FPS") return 97673; // As in its settings.
    app.drawer_page_.focus = rowOf(Id::lossless_frames);
    app.overlayKey(VK_RIGHT);
    const auto changed = app.drawer_page_.rows[static_cast<size_t>(rowOf(Id::lossless_frames))].text;
    if (changed == L"LSFG 3 · do 120 FPS" || !app.lossless_.save_at) return 97674;
    animate();
    // Its frames, as last seen before it was set aside under the panel, beside the game's own.
    app.overlay_snapshot_.fps.status = game_fps::Status::ready; app.overlay_snapshot_.fps.fps = 61; app.overlay_snapshot_.fps.low = 48;
    app.lossless_.frames = 122; app.lossless_.frames_at = app.overlay_opened_at_;
    if (app.overlayFps().shown != 122) return 97694;
    app.drawerPageRepaint();
    if (!capture(L"game-help-panel-engine.png", true)) return 97675;
    {   // Under "Zaawansowane": what applies to the chosen frames, each at once and all of it to the library.
        const auto row = [&](Id id) { return app.drawer_page_.rows[static_cast<size_t>(rowOf(id))]; };
        press(Id::lossless_more);
        if (rowOf(Id::lossless_flow) < 0 || rowOf(Id::lossless_sync) < 0 || !app.lossless_.profile || row(Id::lossless_mode).chosen != app.lossless_.profile->adaptive) return 97695;
        const auto right = [&](Id id, WPARAM key) { app.drawer_page_.focus = rowOf(id); app.overlayKey(key); };
        right(Id::lossless_mode, app.lossless_.profile->adaptive ? VK_LEFT : VK_RIGHT);
        if (row(Id::lossless_amount).unit != (app.lossless_.profile->adaptive ? L" FPS" : L"×")) return 97696;
        right(Id::lossless_flow, VK_LEFT); right(Id::lossless_flow, VK_LEFT); right(Id::lossless_sync, VK_LEFT); right(Id::lossless_latency, VK_LEFT);
        press(Id::lossless_light);
        const auto& now = *app.lossless_.profile;
        if (now.flow != 90 || now.sync != "OFF" || now.latency != 2 || !now.light || row(Id::lossless_flow).value != 90) return 97697;
        animate();
        if (!capture(L"game-help-panel-engine-more.png", true)) return 97698;
        right(Id::lossless_mode, app.lossless_.profile->adaptive ? VK_LEFT : VK_RIGHT);
        press(Id::lossless_light); press(Id::lossless_more);
        if (rowOf(Id::lossless_flow) >= 0) return 97699;
    }
    if (fake_dll->scales) return 97676; // Not while the panel is there.
    app.closeGameOverlay(true); animate(); foreground = target.window;
    app.overlay_snapshot_.target = target;
    if (!wait([&] { app.pollLossless(); return fake_dll->scales == 1; }) || fake_dll->last.frames == 0 || fake_dll->seen.window != reinterpret_cast<uintptr_t>(target.window)) return 97677;
    { std::lock_guard lock(fake->mutex); if (fake->starts || !fake->keys.empty()) return 97678; }
    if (!app.openGameOverlay(target)) return 97679;
    app.drawerPageRepaint(); press(Id::scaling);
    if (app.lossless_.session.wanted() || !fake_dll->closes || rowOf(Id::lossless_frames) >= 0) return 97680;
    app.closeGameOverlay(true); animate();
    if (app.lossless_.save_at) { app.lossless_.save_at = 1; app.pollLossless(); }
    app.launchFlagsBegin(game, nullptr);
    if (!wait([&] { return app.lossless_.session.wanted(); })) return 97681;
    { std::lock_guard lock(fake->mutex); if (fake->starts) return 97682; }
    app.launchFlagsEnd(gameKey(game), L"Ended");
    if (app.lossless_.session.wanted()) return 97683;
    {   // While a game is held or suspended Windows is told not to take it for a hung one, once each way.
        std::vector<bool> told;
        app.quick_resume_.expect_still = [&](bool still) { told.push_back(still); };
        app.still_games_.reset();
        app.pollStillGames(); app.pollStillGames();
        auto& session = app.game_sessions_.at(target.key);
        session.freeze({target.process}); app.pollStillGames(); app.pollStillGames();
        session.thaw(); app.pollStillGames();
        app.quick_resume_.expect_still = [](bool) {};
        if (told != std::vector<bool>{false, true, false}) return 97684;
    }
    app.game_sessions_.erase(target.key); app.friends_progress_ = 0; app.lossless_.session = lossless_scaling::Session();
    // Gone since: the game's choice stays as it was.
    app.lossless_.program.clear(); app.lossless_.backend = {};
    app.openLaunchEditor(game, custom_game_ui::Tab::launch);
    app.customEditorSave();
    if (app.launchFlags(game) != launch_flag::lossless) return 97644;
#endif
    return 0;
}
