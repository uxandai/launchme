#include <xinput.h>

int LauncherUiTest::gameOverlay(HWND window) {
    Launcher app; app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.quick_bar_fold = false; app.settings_.panel_combined = false; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 1800;
    auto library = std::make_unique<LibraryMessage>();
    Game game{5100, L"Overlay fixture"}; game.install_directory = LR"(C:\Fixture\Overlay)";
    library->games = {game}; app.onLibrary(std::move(library));
    app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
    app.trackSession(gameKey(game), game, {});
    const GameWindow target{reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x1234)), {1234, 42}, gameKey(game)};
    GameOverlayMonitor::Snapshot snapshot{target, {game_fps::Status::ready, 117, 83}, 1};
    HWND foreground = target.window, focused = nullptr;
    bool valid = true, allow_show = true;
    int focuses = 0, shows = 0, game_switches = 0, suspends = 0;
    app.overlay_backend_.valid = [&](const GameWindow& value) { return valid && value == target; };
    app.overlay_backend_.foreground = [&] { return foreground; };
    app.overlay_backend_.read = [&] { return snapshot; };
    app.overlay_backend_.focus = [&](HWND value) { focused = foreground = value; ++focuses; };
    app.overlay_backend_.show = [&](OverlayWindow& overlay, const RECT&) {
        ++shows;
        SetWindowPos(overlay.handle(), nullptr, 0, 0, 1600, 900, SWP_NOACTIVATE | SWP_NOZORDER); // Remains hidden.
        if (allow_show) foreground = overlay.handle();
        return allow_show;
    };
    app.quick_resume_.find = [&](const Game&) { return std::vector<GameProcess>{target.process}; };
    app.quick_resume_.focus = [&](const auto&) { ++game_switches; return true; };
    app.quick_resume_.suspend = [&](auto&) { ++suspends; return process_freeze::Result::denied; };
    if (app.openGameOverlay(target) || app.game_overlay_ || shows) return 1801; // Opt-in.
    app.settings_.guide_overlay = true; app.settings_.guide_open_widgets = false; // The bar-first flow below.
    if (app.actionLabel(game) != L"Wróć" || app.menuRows().suspend) return 1802;
    // Keep the existing running-game action, even with Quick Resume off.
    if (!app.switchToGame(game) || game_switches != 1 || suspends) return 1803;
    PadReading pad{true, L"overlay-fixture"};
    app.controller(pad);
    app.settings_.guide_overlay = false;
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.gameOverlayOpen() || app.friends_open_) return 1804;
    app.settings_.guide_overlay = true;
#ifndef _WIN32 // No window over another program's there: nothing opens, and the game is left alone.
    pad.buttons = pad_guide; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.gameOverlayOpen() || app.game_overlay_ || shows || suspends) return 1834;
    // The launcher comes back with the game in play selected.
    return app.screen_ == ScreenMode::shelves && !app.cards_.empty() && gameKey(app.cards_[app.selected_].game) == gameKey(game) ? 0 : 1835;
#endif
    pad.buttons = pad_guide; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (!app.gameOverlayOpen() || shows != 1 || app.overlay_selected_ || suspends) return 1805;
    // XInput does not grant foreground permission. Guide must remain open and
    // accept the pad when Windows leaves the game as the foreground window.
    foreground = target.window;
    app.controller(pad);
    if (!app.gameOverlayOpen()) return 1831;
    app.overlayMessage(app.game_overlay_->handle(), WM_ACTIVATE, WA_INACTIVE, reinterpret_cast<LPARAM>(target.window));
    if (!app.gameOverlayOpen()) return 1832;
    foreground = nullptr;
    app.controller(pad);
    app.overlayMessage(app.game_overlay_->handle(), WM_ACTIVATE, WA_INACTIVE, 0);
    if (!app.gameOverlayOpen()) return 1833;
    foreground = target.window; // The rest of pad navigation also runs without foreground ownership.
    app.overlay_snapshot_ = snapshot;
    const auto captures = [&] {
        wchar_t directory[4096]{};
        const auto n = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", directory, 4096);
        return n && n < 4096 ? std::filesystem::path(directory) : userConfigDirectory();
    }();
    const auto capture = [&](const wchar_t* name) {
        return app.game_overlay_->renderer().captureForTest(captures / name, [&] { app.paint(true); });
    };
    const auto animate = [&] {
        for (int frame = 0; frame < 30 && app.gameOverlayOpen(); ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
    };
    const int plugins = quick_menu::store_slots;
    int widgets_index = -1;
    for (int i = 0; i < quick_menu::count(plugins, true); ++i)
        if (quick_menu::action(i, plugins, true) == quick_menu::Action::widgets) widgets_index = i;
    if (widgets_index < 0) return 1881;
    const auto selectWidgets = [&] {
        for (int i = 0; i < quick_menu::count(plugins, true) && app.overlay_selected_ != widgets_index; ++i)
            app.overlayKey(app.overlay_selected_ < widgets_index ? VK_RIGHT : VK_LEFT);
    };
    if (app.overlay_motion_.bar != 0 || app.overlay_motion_.opacity != 0) return 1849;
    app.tickGameOverlay(app.overlay_tick_at_ + 16);
    if (app.overlay_motion_.bar <= 0 || app.overlay_motion_.bar >= 1) return 1850;
    if (!capture(L"game-guide-opening.png")) return 1851;
    animate();
    if (app.overlay_motion_.bar != 1 || app.overlay_motion_.opacity != 1) return 1852;
    if (!capture(L"game-guide-bar.png")) return 1806;
    // The interactive surface also has a real transparent UpdateLayeredWindow target.
    ViewContext context; context.guide_overlay = true; context.quick_progress = 1;
    if (!app.game_overlay_->renderer().paintOverlay(context)) return 1807;
    const int scrim_alpha = app.game_overlay_->renderer().overlayAlphaForTest(800, 400);
    if (scrim_alpha < 30 || scrim_alpha > 60 || app.game_overlay_->renderer().overlayAlphaForTest(800, 899) < 200) return 1827;
    { // The glass game bar: the same Guide in the other look, the FPS and the display's mode beside the icons.
        app.settings_.overlay_style = AppSettings::OverlayStyle::glass;
        app.overlay_display_ = {2560, 1440, 144, true, display_mode::Vrr::on, {48, 144}};
        const auto saved_fps = app.overlay_snapshot_.fps;
        app.overlay_snapshot_.fps.status = game_fps::Status::ready; app.overlay_snapshot_.fps.fps = 117;
        app.overlay_selected_ = 3;
        for (int frame = 0; frame < 120; ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
        const auto view = app.drawerViewport();
        if (std::abs(app.overlay_motion_.circle.value - quick_menu::guideCenter(view.width, 3, true)) > 2) return 15620;
        for (int i = 0; i < quick_menu::guide_count; ++i)
            if (quick_menu::guideHit(view.width, view.height, quick_menu::guideCenter(view.width, i, true), quick_menu::guideCenterY(view.height, 1, true), 1, true) != i) return 15621;
        if (!capture(L"game-guide-glass-bar.png")) return 15622;
        // Left from Start reaches the FPS card; A opens the in-game widget's options there; Right goes back to Start.
        app.overlay_selected_ = 0;
        app.overlayKey(VK_LEFT);
        if (!app.overlay_fps_focus_ || app.overlay_selected_ != 0) return 15628;
        for (int frame = 0; frame < 120; ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
        if (std::abs(app.overlay_motion_.circle.value - quick_menu::glass::fpsCenter(view.width)) > 2) return 15629;
        if (!capture(L"game-guide-glass-fps.png")) return 15630;
        app.overlayKey(VK_LEFT); // Nothing further left.
        if (!app.overlay_fps_focus_) return 15631;
        app.overlayKey(VK_RETURN);
        if (!app.hud_menu_ || !app.power_menu_ || app.hud_menu_kind_ != Launcher::MenuKind::hud) return 15632;
        app.overlayKey(VK_ESCAPE);
        if (app.power_menu_ || !app.gameOverlayOpen() || !app.overlay_fps_focus_) return 15633;
        app.overlayKey(VK_RIGHT);
        if (app.overlay_fps_focus_ || app.overlay_selected_ != 0) return 15634;
        // A click on the card does the same.
        app.overlayClick(quick_menu::glass::fpsCenter(view.width) * view.scale, quick_menu::guideCenterY(view.height, 1, true) * view.scale);
        if (!app.overlay_fps_focus_ || !app.hud_menu_ || !app.power_menu_) return 15635;
        app.overlayKey(VK_ESCAPE); app.overlayKey(VK_RIGHT);
        if (app.power_menu_ || app.overlay_fps_focus_) return 15636;
        { // Kontrolery and Dźwięk as the compact menu over the bar: the game stays in front, the keys and the pad drive it.
            auto fake = std::make_unique<FakeDevices>();
            auto* devices = fake.get();
            devices->data.revision = 1;
            devices->data.audio[0].available = true; devices->data.audio[0].volume = 0.5f; devices->data.audio[0].endpoint = L"out1";
            devices->data.endpoints = {{L"out1", L"Głośniki", false, true}, {L"out2", L"Słuchawki", false, false}, {L"in1", L"Mikrofon", true, true}};
            devices::Controller pad_row{L"pad0", L"Xbox Wireless Controller", L"Bluetooth", devices::Picture::xbox};
            pad_row.battery = 80; pad_row.bluetooth_id = L"bt1";
            devices->data.controllers = {pad_row, {L"pad1", L"DualSense", L"USB", devices::Picture::dualsense}};
            auto saved_service = std::move(app.device_service_);
            app.device_service_ = std::move(fake);
            app.settings_.device_menu = AppSettings::DeviceMenu::compact;
            const auto indexOf = [&](quick_menu::Action wanted) {
                for (int i = 0; i < quick_menu::count(plugins, true); ++i) if (quick_menu::action(i, plugins, true) == wanted) return i;
                return -1;
            };
            app.overlay_selected_ = indexOf(quick_menu::Action::audio);
            app.overlayKey(VK_RETURN);
            if (!app.device_popup_ || !app.device_popup_->overlay || app.device_popup_->panel != devices::Panel::audio || !app.gameOverlayOpen()) return 15640;
            app.pollDevicePopup();
            if (app.device_popup_->rows.size() != 5 || app.device_popup_->selected != 0) return 15641; // Volume, mute, two outputs, more.
            // A on the slider gives it the focus (no mute); only then Left / Right are the volume.
            app.overlayKey(VK_RETURN);
            if (!app.device_popup_->editing || !devices->actions.empty()) return 15665;
            app.overlayKey(VK_RIGHT);
            if (devices->actions.empty() || devices->actions.back().action != devices::Action::volume || std::abs(devices->actions.back().value - 0.52f) > 0.001f) return 15642;
            for (int frame = 0; frame < 60; ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
            if (!capture(L"game-guide-audio-popup.png")) return 15643;
            app.overlayKey(VK_DOWN); app.overlayKey(VK_DOWN); app.overlayKey(VK_DOWN);
            app.overlayKey(VK_RETURN);
            if (devices->actions.back().action != devices::Action::endpoint || devices->actions.back().id != L"out2") return 15644;
            app.overlayKey(VK_DOWN); app.overlayKey(VK_DOWN); // Past "Więcej": back to the bar.
            if (app.device_popup_ || !app.gameOverlayOpen()) return 15645;
            app.overlay_selected_ = indexOf(quick_menu::Action::controllers);
            for (int frame = 0; frame < 60; ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
            app.overlayKey(VK_RETURN); app.pollDevicePopup();
            if (!app.device_popup_ || app.device_popup_->rows.size() != 4 || app.device_popup_->rows[0].kind != device_popup::Kind::pad) return 15646;
            if (!capture(L"game-guide-controllers-popup.png")) return 15647;
            if (!app.device_popup_) return 15661;
            if (app.device_popup_->selected != 0) return 15662;
            if (app.device_popup_->rows[0].target != L"bt1") return 15663;
            const auto before = devices->actions.size();
            app.overlayKey(VK_RETURN);
            if (devices->actions.size() == before) return 15664;
            if (devices->actions.back().action != devices::Action::disconnect || devices->actions.back().id != L"bt1") return 15648;
            // The mouse: a click on a row acts, anywhere else shuts the menu; Escape shuts it and leaves the bar.
            app.overlayClick(10 * view.scale, 10 * view.scale);
            if (app.device_popup_ || !app.gameOverlayOpen()) return 15649;
            app.overlayKey(VK_RETURN); app.pollDevicePopup();
            app.overlayKey(VK_ESCAPE);
            if (app.device_popup_ || !app.gameOverlayOpen()) return 15650;
            // Left off the slider: the menu shuts and the bar's focus moves on (Kontrolery's neighbour).
            const int controllers = indexOf(quick_menu::Action::controllers);
            app.overlay_selected_ = controllers;
            app.overlayKey(VK_RETURN);
            app.overlayKey(VK_LEFT);
            if (app.device_popup_ || app.overlay_selected_ != controllers - 1 || !app.gameOverlayOpen()) return 15671;
            app.device_service_ = std::move(saved_service);
        }
        app.settings_.overlay_style = AppSettings::OverlayStyle::circles; app.overlay_snapshot_.fps = saved_fps;
        app.overlay_selected_ = 0;
        for (int frame = 0; frame < 120; ++frame) app.tickGameOverlay(app.overlay_tick_at_ + 16);
    }
    app.settings_.hud_level = AppSettings::HudLevel::custom; // The detailed settings below; the levels: hud_ui_cases.hpp.
    app.settings_.game_fps = true; app.settings_.game_fps_low = true;
    pad.id = L"overlay-steam-virtual"; // Options must not act on a physical -> virtual identity handoff.
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.friends_open_ || app.overlay_selected_ != 0 || app.overlay_closing_) return 1882;
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad); // Nor on the same identity.
    pad.buttons = 0; app.controller(pad);
    app.overlayKeyboard(VK_TAB, false, false); // Ignore Steam Input's keyboard mapping too.
    if (app.friends_open_ || app.overlay_closing_) return 1883;
    // Guide -> Widgets -> A opens the drawer in the overlay, without focusing the dashboard.
    for (int i = 0; i < widgets_index; ++i) {
        pad.buttons = XINPUT_GAMEPAD_DPAD_RIGHT; app.controller(pad);
        pad.buttons = 0; app.controller(pad);
    }
    if (app.overlay_selected_ != widgets_index) return 1884;
    animate();
    if (!capture(L"game-guide-widgets-button.png")) return 1885;
    pad.buttons = XINPUT_GAMEPAD_A; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    const auto overlay_tiles = app.dashboardLayout().items;
    if (!app.friends_open_ || app.friends_list_ || app.dashboardTileCount() != friends_layout::dashboard::tile_count + 1 ||
        std::any_of(overlay_tiles.begin(), overlay_tiles.end(), [](const auto& item) { return item.id.empty() || item.id == "profile"; })) return 1808; // No profile over a game.
    if (focuses || shows != 1 || !app.gameOverlayOpen()) return 1886;
    app.couch_category_pending_ = true;
    app.focusCouchCategory(); // A virtual second pad must not close the Guide drawer.
    if (!app.couch_category_pending_ || !app.friends_open_) return 1857;
    app.couch_category_pending_ = false;
    // Options and its mapped Tab also leave an already-open drawer untouched.
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    app.overlayKeyboard(VK_TAB, false, false);
    if (!app.friends_open_ || app.overlay_closing_) return 1848;
    app.tickGameOverlay(app.overlay_tick_at_ + 16);
    if (app.overlay_motion_.drawer <= 0 || app.overlay_motion_.drawer >= 1) return 1853;
    animate();
    if (app.overlay_motion_.drawer != 1 || app.overlay_motion_.bar != 0) return 1854;
    { // The game in play stands first, with the screenshot as a button on it, then a row of icons.
        using board = friends_layout::dashboard::Tile;
        const auto first = app.dashboardLayout().items;
        if (first.size() < 6 || first[0].id != "game" || first[0].size != widgets::Size::wide ||
            std::any_of(first.begin(), first.end(), [](const auto& item) { return item.id == "capture"; }) || app.dashboard_tile_ != static_cast<int>(board::game)) return 28101;
        for (int i = 1; i < 4; ++i) if (first[static_cast<size_t>(i)].size != widgets::Size::icon || first[static_cast<size_t>(i)].box.top != first[1].box.top) return 28102;
        if (!capture(L"game-guide-widgets-game.png")) return 28103;
        app.overlayKey(VK_RETURN); // Its page: pause, close, the frame limit.
        if (app.drawer_page_.page != drawer_page::Page::game || app.drawer_page_.rows.size() < 3) return 28104;
        animate();
        if (!capture(L"game-guide-widgets-game-page.png")) return 28105;
        app.overlayKey(VK_ESCAPE);
        if (app.drawer_page_ || !app.friends_open_ || !app.gameOverlayOpen()) return 28106;
        // Arranging keeps what is seen.
        const auto saved = app.settings_.widget_layout;
        app.dashboardEdit(true);
        const auto arranged = app.dashboardLayout().items;
        if (arranged.size() < first.size() || !app.gameWidgetsPlaced()) return 28107;
        for (size_t i = 0; i < first.size(); ++i) if (arranged[i].id != first[i].id || arranged[i].size != first[i].size) return 28108;
        app.dashboardEdit(false);
        app.settings_.widget_layout = saved; app.settings_dirty_ = false;
        app.dashboard_tile_ = 0; // Steam.
    }
    app.overlayKey(VK_DOWN); // Wydajność (processor, graphics card and FPS in one widget) under Steam.
    if (app.dashboard_tile_ != static_cast<int>(friends_layout::dashboard::Tile::cpu)) return 1809;
    // A click on Wydajność opens the widget's options, as a power menu does: the master switch on top, then each line and the look.
    app.settings_.hud_pins.clear(); app.settings_dirty_ = false; app.settings_.hud_enabled = true;
    app.overlayKey(VK_RETURN);
    if (!app.gameOverlayOpen() || !app.powerMenuOpen() || !app.hud_menu_ || app.settings_.hud_pins.size() != 0) return 1810;
    using HudAction = Launcher::HudAction;
#ifdef _WIN32
    constexpr size_t hud_rows = 19; // The loads and the font are Launchme's own counter's.
#else
    constexpr size_t hud_rows = 16;
#endif
    const auto hudRow = [&](HudAction action, const char* key = "") {
        for (size_t i = 0; i < app.hud_menu_rows_.size(); ++i)
            if (app.hud_menu_rows_[i].action == action && app.hud_menu_rows_[i].key == key) return static_cast<int>(i);
        return -1;
    };
    const auto hudPick = [&](HudAction action, const char* key = "") {
        const int row = hudRow(action, key);
        if (row < 0) return false;
        app.power_menu_ = row; app.overlayKey(VK_RETURN);
        return true;
    };
    if (app.hud_menu_rows_.size() != hud_rows || hudRow(HudAction::level) != 0 || hudRow(HudAction::master) != 1 || hudRow(HudAction::pin, "fps") != 2 ||
        app.hud_menu_rows_.back().action != HudAction::close || !app.hud_menu_rows_.back().gap) return 9860;
    if (!capture(L"game-guide-hud-options.png")) return 1811;
    if (!hudPick(HudAction::pin, "fps") || !hudPick(HudAction::pin, "cpu")) return 9861; // The dialog stays open.
    if (!app.powerMenuOpen() || !app.settings_dirty_ || app.settings_.hud_pins != std::vector<std::string>{"fps", "cpu"} ||
        app.hud_menu_rows_[2].toggle != 1 || app.hud_menu_rows_[3].toggle != 1 || app.hud_menu_rows_[4].toggle != 0) return 9875;
    if (!hudPick(HudAction::layout) || app.settings_.hud_layout != 1) return 9862; // A strip.
    if (!hudPick(HudAction::colors) || !app.settings_.hud_label_colors) return 9863;
    if (!hudPick(HudAction::size) || app.settings_.hud_size != 90) return 9864; // 100 -> 90.
    for (int i = 0; i < 4; ++i) hudPick(HudAction::size); // 80, 70, 60, 50.
    if (app.settings_.hud_size != 50) return 9865;
    hudPick(HudAction::size); // ... and round to the largest again.
    if (app.settings_.hud_size != 150) return 9866;
    if (!hudPick(HudAction::graph) || !app.settings_.fps_graph) return 9867;
    // Left / Right: a switch off and on, a value one step; the dialog scrolls past its eight rows.
    app.power_menu_ = hudRow(HudAction::colors); app.overlayKey(VK_LEFT);
    if (app.settings_.hud_label_colors) return 9880;
    app.overlayKey(VK_RIGHT);
    if (!app.settings_.hud_label_colors) return 9881;
    app.power_menu_ = hudRow(HudAction::size); app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT);
    if (app.settings_.hud_size != 130) return 9882;
    app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT);
    if (app.settings_.hud_size != 150) return 9883; // Not past the largest.
    app.settings_.fps_limiter = false;
    app.power_menu_ = hudRow(HudAction::limiter); app.overlayKey(VK_RIGHT);
    if (!app.settings_.fps_limiter || hudRow(HudAction::limit) < 0 || hudRow(HudAction::mode) < 0) return 9884; // Its limit and mode appear.
    app.power_menu_ = hudRow(HudAction::limit);
    for (int i = 0; i < 4; ++i) app.overlayKey(VK_RIGHT); // Bez limitu, 30, 40, 45, 60.
    const int limited = app.overlay_snapshot_.target ? app.gameFpsLimit(app.overlay_snapshot_.target->key) : app.settings_.fps_limit;
    if (limited != 60) return 9885;
    app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT);
    if ((app.overlay_snapshot_.target ? app.gameFpsLimit(app.overlay_snapshot_.target->key) : app.settings_.fps_limit) != 90) return 9886;
    app.overlayKey(VK_LEFT);
    if ((app.overlay_snapshot_.target ? app.gameFpsLimit(app.overlay_snapshot_.target->key) : app.settings_.fps_limit) != 72) return 9887;
    app.power_menu_ = hudRow(HudAction::mode); app.overlayKey(VK_RIGHT);
    if (app.settings_.fps_limit_mode != 1) return 9888;
    app.overlayKey(VK_LEFT);
    if (app.settings_.fps_limit_mode != 0) return 9889;
    if (app.hud_menu_first_ == 0 || !capture(L"game-guide-hud-options-scrolled.png")) return 9890; // The window followed the row.
    app.settings_.fps_limiter = false; app.settings_.fps_game_limits.clear(); app.settings_.fps_limit = 0; app.buildHudMenu();
    // The master switch hides every row below it and the widget altogether; the lines are remembered.
    if (!hudPick(HudAction::master) || app.settings_.hud_enabled || app.hud_menu_rows_.size() != 4 ||
        app.settings_.hud_pins != std::vector<std::string>{"fps", "cpu"} || *app.power_menu_ != 1) return 9876;
    if (!capture(L"game-guide-hud-options-off.png")) return 9877;
    if (!hudPick(HudAction::master) || !app.settings_.hud_enabled || app.hud_menu_rows_.size() != hud_rows) return 9878;
    app.settings_.hud_pins.clear(); app.settings_.hud_layout = 0; app.settings_.hud_label_colors = false; app.settings_.fps_graph = false;
    if (!hudPick(HudAction::close)) return 9879;
    if (!app.gameOverlayOpen() || app.powerMenuOpen() || app.hud_menu_) return 9868;
    app.toggleHudPin("fps"); // The dot on the tile.
    if (!capture(L"game-guide-widgets.png")) return 9869; // With the pin's dot.
    app.settings_.fps_graph = true; // The curve in the tile: a steady 8 ms with one hitch.
    app.overlay_snapshot_.fps.graph.assign(96, 8.3f);
    for (int i = 60; i < 64; ++i) app.overlay_snapshot_.fps.graph[i] = 52.0f;
    app.invalidateGameOverlay();
    if (!capture(L"game-guide-fps-graph.png")) return 2003;
    app.settings_.fps_graph = false; app.overlay_snapshot_.fps.graph.clear();
    app.settings_.hud_layout = 0; app.settings_.hud_label_colors = false; app.settings_.hud_size = 100;
    app.toggleHudPin("fps"); // Let go again, as the old click did.
    if (!app.gameOverlayOpen() || !app.settings_.hud_pins.empty()) return 1990;
    app.overlay_snapshot_.fps = {game_fps::Status::denied};
    if (!capture(L"game-guide-fps-denied.png")) return 1834;
    app.overlay_snapshot_ = snapshot;
    // The same widget editor in Guide, including key-up, pad holds and mouse capture.
    // Placed by hand, Steam first: until then the game's own tile and the screenshot button stand above it.
    app.settings_.widget_layout = {{"steam", widgets::Size::square, false}, {"game", widgets::Size::wide, false}, {"capture", widgets::Size::icon, false}};
    app.dashboard_tile_ = 0;
    app.overlayKey(VK_UP); app.overlayKey(VK_RIGHT); app.overlayKey(VK_RETURN); app.overlayKey(VK_DOWN); // Up: Zasilanie, Right: organize.
    if (!app.dashboardEditing() || app.dashboard_tile_ != 0) return 1870;
    const HWND overlay_hwnd = app.game_overlay_->handle();
    app.overlayMessage(overlay_hwnd, WM_KEYDOWN, VK_RETURN, 0);
    app.overlayMessage(overlay_hwnd, WM_KEYUP, VK_RETURN, 0);
    if (app.dashboardLayout().items.front().size != widgets::Size::wide) return 1871;
    pad.buttons = XINPUT_GAMEPAD_A; app.controller(pad); app.dashboard_pressed_at_ -= 500;
    pad.buttons |= XINPUT_GAMEPAD_DPAD_DOWN; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.dashboardLayout().items.front().id == "steam" || app.dashboard_grabbed_) return 1872;
    const auto widget_rect = app.dashboardLayout().tile(0, 1600 - friends_layout::drawer_width, app.dashboard_scroll_);
    const auto mouse = MAKELPARAM(static_cast<int>((widget_rect.left + widget_rect.right) / 2), static_cast<int>((widget_rect.top + widget_rect.bottom) / 2));
    app.overlayMessage(overlay_hwnd, WM_LBUTTONDOWN, 0, mouse);
    app.overlayMessage(overlay_hwnd, WM_CAPTURECHANGED, 0, 0);
    const auto before_cancelled_release = app.settings_.widget_layout;
    app.overlayMessage(overlay_hwnd, WM_LBUTTONUP, 0, mouse);
    if (app.settings_.widget_layout != before_cancelled_release) return 1975;
    app.overlayMessage(overlay_hwnd, WM_LBUTTONDOWN, 0, mouse);
    app.overlayMessage(overlay_hwnd, WM_LBUTTONUP, 0, mouse);
    const auto steam = std::find_if(app.settings_.widget_layout.begin(), app.settings_.widget_layout.end(), [](const auto& p) { return p.id == "steam"; });
    if (steam == app.settings_.widget_layout.end() || steam->size != widgets::Size::icon) return 1873;
    app.overlayKey(VK_ESCAPE);
    if (!app.friends_open_ || app.dashboardEditing() || !app.gameOverlayOpen()) return 1874;
    app.settings_.widget_layout.clear(); app.settings_dirty_ = true; app.saveSettings(); app.dashboard_scroll_ = 0;
    app.overlayKey(VK_ESCAPE);
    if (app.friends_open_ || !app.gameOverlayOpen() || app.overlay_selected_ != widgets_index) return 1812;
    animate();
    app.overlayKey(VK_ESCAPE);
    if (!app.gameOverlayOpen() || !app.overlay_closing_) return 1855;
    app.tickGameOverlay(app.overlay_tick_at_ + 16);
    if (app.overlay_motion_.opacity <= 0 || app.overlay_motion_.opacity >= 1) return 1856;
    animate();
    if (app.gameOverlayOpen() || focused != target.window || focuses != 1) return 1813;
#ifdef _WIN32
    const auto overlay_windows = [] {
        int count = 0;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND handle, LPARAM value) -> BOOL {
            wchar_t name[80]{}; GetClassNameW(handle, name, 80);
            if (std::wstring_view(name) == L"LaunchmeGameOverlay") ++*reinterpret_cast<int*>(value);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&count));
        return count;
    };
#else
    const auto overlay_windows = [] { return 0; };
#endif
    const int windows_before = overlay_windows();
    app.next_overlay_poll_ = 0; app.pollGameOverlay();
    if (overlay_windows() != windows_before || IsWindowVisible(app.game_overlay_->handle())) return 1835;
    // The bar starts on the game's page: it opens over the game, and Back shows the bar again.
    if (!app.openGameOverlay(target)) return 1814;
    app.overlayKey(VK_RETURN); animate();
    if (!app.gameOverlayOpen() || !app.friends_open_ || app.drawer_page_.page != drawer_page::Page::game || focused != target.window) return 28110;
    if (!capture(L"game-guide-page-from-bar.png")) return 28111;
    app.overlayKey(VK_ESCAPE); animate();
    if (app.friends_open_ || !app.gameOverlayOpen() || app.overlay_selected_ != 0) return 28112;
    // Select Home. The only action is to activate the dashboard: no new game.
    while (quick_menu::action(app.overlay_selected_, plugins, true) != quick_menu::Action::dashboard) app.overlayKey(VK_RIGHT);
    app.overlayKey(VK_RETURN);
    if (app.gameOverlayOpen() || focused != window || app.screen_ != ScreenMode::shelves ||
        app.actionLabel(game) != L"Wróć" || suspends || game_switches != 1) return 1815;
    if (!app.openGameOverlay(target)) return 1816;
    animate();
    const float widgets_x = quick_menu::center(1600, widgets_index, plugins, true);
    app.overlayClick(widgets_x, quick_menu::centerY(900, 1, true)); animate();
    if (!app.friends_open_ || app.overlay_selected_ != widgets_index || focused != window) return 1887;
    const auto tile = app.dashboardLayout().tile(static_cast<int>(friends_layout::dashboard::Tile::cpu), 1600 - friends_layout::drawer_width);
    app.overlayClick((tile.left + tile.right) * 0.5f, (tile.top + tile.bottom) * 0.5f);
    if (!app.hud_menu_ || !app.powerMenuOpen() || !app.friends_open_) return 1817; // The mouse opens the options too...
    {
        const auto options = app.powerMenuGeometryFor(1600, 900);
        const auto row = options.row(2);
        app.overlayClick((row.left + row.right) * 0.5f, (row.top + row.bottom) * 0.5f); // ...and a click on the FPS row pins it.
    }
    if (app.settings_.hud_pins != std::vector<std::string>{"fps"} || !app.powerMenuOpen()) return 9873;
    app.closePowerMenu();
    app.settings_.hud_pins.clear();
    const int before = focuses;
    foreground = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x5678));
    app.overlayMessage(app.game_overlay_->handle(), WM_ACTIVATE, WA_INACTIVE, reinterpret_cast<LPARAM>(foreground));
    if (app.gameOverlayOpen() || focuses != before) return 1818; // Alt+Tab to another app never steals focus back.
    allow_show = false;
    if (app.openGameOverlay(target) || app.gameOverlayOpen()) return 1819;
    allow_show = true;
    if (!app.openGameOverlay(target)) return 1820;
    valid = false; app.closeGameOverlay(true);
    if (focuses != before || app.gameOverlayOpen()) return 1821; // Exited/reused process identity.
    valid = true;
    if (!app.openGameOverlay(target)) return 1822;
    app.settings_.guide_overlay = false; app.configureGameOverlay();
    if (app.gameOverlayOpen() || focuses != before + 1) return 1823;

    // A newly discovered window gets the same running session immediately;
    // exiting through Guide still opens the existing frozen-games prompt.
    app.game_sessions_.clear(); app.settings_.guide_overlay = true;
    if (!app.openGameOverlay(target) || app.actionLabel(game) != L"Wróć") return 1828;
    app.game_sessions_.at(gameKey(game)).freeze({target.process});
    if (!app.requestClose() || app.gameOverlayOpen() || !app.exitPromptOpen() || focused != window) return 1829;
    app.exit_prompt_.reset(); app.game_sessions_.clear();

    // X closes the game behind Guide, not another running game selected in the
    // hidden dashboard. Opening/cancelling/repeating the dialog never terminates.
    const Game other{5200, L"Other running game"};
    app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
    app.trackSession(gameKey(game), game, {target.process});
    app.game_sessions_.try_emplace(gameKey(other), 0).first->second.observe(GameActivity::running, 1);
    app.trackSession(gameKey(other), other, {{5678, 51}});
    app.cards_ = {GameCard{other}}; app.selected_ = 0;
    app.quick_resume_.find = [&](const Game& value) {
        return value.app_id == game.app_id ? std::vector<GameProcess>{target.process} : std::vector<GameProcess>{{5678, 51}};
    };
    std::vector<uint32_t> terminated;
    bool deny_close = true;
    app.quick_resume_.terminate = [&](const auto& processes) {
        for (const auto& process : processes) terminated.push_back(process.pid);
        return deny_close ? process_freeze::Result::denied : process_freeze::Result::ok;
    };
    if (!app.openGameOverlay(target)) return 1840;
    animate();
    const bool saved_quick_resume = app.settings_.quick_resume;
    app.settings_.quick_resume = false;
    const auto closeMenu = [&] { return app.power_menu_ && app.hud_menu_ && app.hud_menu_kind_ == Launcher::MenuKind::game_close; };
    while (quick_menu::action(app.overlay_selected_, plugins, true) != quick_menu::Action::close_game) app.overlayKey(VK_RIGHT); // Past Przełącz grę.
    app.overlayKey(VK_RETURN);
    // A menu like Zasilanie: Zamknij grę (danger) and Anuluj, Anuluj chosen first. Without quick resume no Wstrzymaj.
    if (!closeMenu() || app.hud_menu_rows_.size() != 2 || *app.power_menu_ != 1 || !terminated.empty()) return 1841;
    if (!app.hud_menu_rows_[0].danger || app.hud_menu_rows_[0].action != Launcher::HudAction::close_game) return 1848;
    if (!capture(L"game-guide-close-confirm.png")) return 1842;
    app.overlayKey(VK_RETURN, true);
    if (!closeMenu() || !terminated.empty()) return 1843;
    app.overlayKey(VK_RETURN); // Default Cancel.
    if (app.power_menu_ || !app.gameOverlayOpen() || !terminated.empty()) return 1844;
    app.overlayAccept(); app.overlayKey(VK_ESCAPE);
    if (app.power_menu_ || !app.gameOverlayOpen() || !terminated.empty()) return 1845;
    // With quick resume on, the first row suspends the game and returns to the launcher; a denial keeps Guide open.
    app.settings_.quick_resume = true;
    std::vector<uint32_t> suspended;
    bool deny_suspend = true;
    app.quick_resume_.suspend = [&](std::vector<GameProcess>& processes) {
        for (const auto& process : processes) suspended.push_back(process.pid);
        return deny_suspend ? process_freeze::Result::denied : process_freeze::Result::ok;
    };
    app.overlayAccept();
    if (!closeMenu() || app.hud_menu_rows_.size() != 3 || app.hud_menu_rows_[0].action != Launcher::HudAction::suspend_game) return 1849;
    app.overlayKey(VK_UP); app.overlayKey(VK_UP); app.overlayKey(VK_RETURN);
    if (app.power_menu_ || !app.gameOverlayOpen() || suspended != std::vector<uint32_t>{1234} || app.notifications_.empty() ||
        app.game_sessions_.at(gameKey(game)).frozen()) return 1850;
    app.settings_.quick_resume = false; app.notifications_.clear(); // Back to two rows for the close flow below.
    app.overlayAccept(); app.overlayKey(VK_UP); app.overlayKey(VK_RETURN);
    if (!app.gameOverlayOpen() || !app.game_sessions_.contains(gameKey(game)) ||
        terminated != std::vector<uint32_t>{1234} || app.notifications_.empty()) return 1846;
    deny_close = false;
    app.overlayAccept(); app.overlayKey(VK_UP); app.overlayKey(VK_RETURN);
    if (app.gameOverlayOpen() || app.game_sessions_.contains(gameKey(game)) || !app.game_sessions_.contains(gameKey(other)) ||
        terminated != std::vector<uint32_t>{1234, 1234} || focused != window) return 1847;
    app.settings_.quick_resume = saved_quick_resume;

    // Controllers, Sound and Settings from Guide: leaving them returns to the game (Menu kontrolerów i dźwięku:
    // Pełnoekranowe; the compact menu is checked with the glass bar above).
    app.settings_.device_menu = AppSettings::DeviceMenu::full;
    for (const int index : {7, 5, 4}) { // Settings, Sound, Controllers (after Gra, Przełącz grę, Zamknij grę and Start).
        app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
        app.trackSession(gameKey(game), game, {target.process});
        app.overlayKey(VK_HOME); // Whatever was open before.
        if (!app.openGameOverlay(target)) return 9873;
        animate();
        app.overlay_selected_ = index;
        focused = window;
        app.overlayAccept();
        if (app.gameOverlayOpen() || !app.overlay_return_ || !(app.settingsOpen() || app.devicesOpen())) return 9874;
        app.tick();
        if (!app.overlay_return_ || focused != window) return 9875; // Still in the screen: no return yet.
        app.back();
        app.tick();
        if (app.overlay_return_ || focused != target.window) return 9876;
    }

    // Options never opens Guide: normal presses, holding, a virtual identity handoff,
    // and reconnecting with the button down. No window/focus side effects.
    foreground = target.window;
    const int before_options_shows = shows, before_options_focuses = focuses;
    pad.buttons = 0; app.controller(pad);
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    app.pad_start_.update(true, GetTickCount64() + HoldGesture::threshold_ms + 1);
    app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.gameOverlayOpen() || app.friends_open_ || app.power_menu_ || app.devicesOpen()) return 1860;
    pad.id = L"overlay-direct-virtual";
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    app.pad_last_seen_ = GetTickCount64() - 500;
    app.controller(PadReading{});
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.gameOverlayOpen() || app.friends_open_ || shows != before_options_shows || focuses != before_options_focuses) return 1864;
    // Guide still opens the bar; Guide again closes everything directly from Widgets.
    pad.buttons = pad_guide; app.controller(pad);
    pad.buttons = 0; app.controller(pad); animate();
    if (!app.gameOverlayOpen() || app.friends_open_ || app.overlay_motion_.bar != 1) return 1865;
    selectWidgets(); app.overlayKey(VK_RETURN); animate();
    pad.buttons = pad_guide; app.controller(pad);
    pad.buttons = 0; app.controller(pad); animate();
    if (app.gameOverlayOpen() || app.friends_open_ || focused != target.window) return 1866;

    // Shift+Tab belongs to Guide only over a recognized game or its overlay;
    // desktop/launcher backwards-Tab navigation must remain available.
    app.overlay_snapshot_ = snapshot;
    app.settings_.guide_overlay = false;
    app.guideKeyboardHotkey();
    if (app.guideHotkeyWanted() || app.gameOverlayOpen()) return 1870;
    app.settings_.guide_overlay = true;
    foreground = window;
    app.guideKeyboardHotkey();
    if (app.guideHotkeyWanted() || app.gameOverlayOpen()) return 1871;
    foreground = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x5678));
    app.guideKeyboardHotkey();
    if (app.guideHotkeyWanted() || app.gameOverlayOpen()) return 1872;
    foreground = target.window;
    if (!app.guideHotkeyWanted()) return 1873;
    app.guideKeyboardHotkey(); animate();
    if (!app.gameOverlayOpen() || app.friends_open_) return 1874;
    app.overlayKeyboard(VK_TAB, false, false); animate();
    if (app.friends_open_) return 1888;
    selectWidgets(); app.overlayKeyboard(VK_RETURN, false, false); animate();
    if (!app.friends_open_ || app.overlay_closing_) return 1875;
    app.overlayKeyboard(VK_TAB, true, true); // A held chord does not toggle repeatedly.
    if (app.overlay_closing_) return 1876;
    app.guide_hotkey_active_ = true; // Simulate successful registration, without taking a real system hotkey.
    app.overlayKeyboard(VK_TAB, false, true);
    if (app.overlay_closing_ || !app.friends_open_) return 1877; // WM_KEYDOWN is not a second toggle.
    app.guideKeyboardHotkey(); animate(); // The WM_HOTKEY action closes both panes.
    app.guide_hotkey_active_ = false;
    if (app.gameOverlayOpen() || focused != target.window) return 1878;
    if (!app.openGameOverlay(target)) return 1879;
    selectWidgets(); app.overlayKey(VK_RETURN); animate();
    app.overlayKeyboard(VK_TAB, false, true); animate(); // Focused-window fallback also closes Widgets.
    if (app.gameOverlayOpen()) return 1880;
    // By default Guide in a game opens on the widgets, without a second click on the bar.
    app.settings_.guide_open_widgets = true;
    if (!app.openGameOverlay(target, true) || !app.friends_open_) return 1991;
    app.dismissGameOverlay(); animate();
    app.settings_.guide_open_widgets = false;
    if (app.gameOverlayOpen()) return 1992;

    // Ustawienia → Tryb gry → Limit klatek (the limiter and the limits of single games) and Licznik wydajności
    // (the counter; at the custom level its detailed rows too).
    {
        using settings_ui::Id;
        app.settings_.game_fps = true; app.settings_.fps_limiter = true; app.settings_.fps_limit = 60; app.settings_.fps_graph = true;
        app.overlay_snapshot_ = snapshot;
        app.screen_ = ScreenMode::settings;
        app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::gaming));
        app.buildSettingsRows();
        if (!app.revealSetting(Id::fps_limiter) || !app.settings_state_.at(settings_ui::Page::fps_limiter)) return 1994;
        const auto find = [&](Id id) { return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& row) { return row.id == id; }); };
        for (const auto id : {Id::fps_limiter, Id::fps_limit, Id::fps_limit_mode, Id::fps_badges, Id::fps_limit_precise, Id::fps_limiter_status, Id::fps_game_limit})
            if (find(id) == app.settings_rows_.end()) return 1995;
        if (find(Id::game_fps) != app.settings_rows_.end() || find(Id::hud_size) != app.settings_rows_.end()) return 2008; // The counter has its own page.
        // What the widget over the game shows: a switch for each line.
        app.closeSettingsPage();
        if (!app.revealSetting(Id::hud_level) || !app.settings_state_.at(settings_ui::Page::hud)) return 2009;
        if (std::count_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& row) { return row.id == Id::hud_pin; }) != 5) return 2004;
        for (const auto id : {Id::game_fps, Id::fps_graph, Id::hud_enabled, Id::hud_layout, Id::hud_label_colors, Id::hud_size, Id::cpu_temp_source})
            if (find(id) == app.settings_rows_.end()) return 9870;
        app.settings_state_.choice = 1; app.settingsChoose(*find(Id::hud_layout));
        app.settingsToggle(*find(Id::hud_label_colors));
        if (!app.revealSetting(Id::hud_size)) return 9871;
        app.settingsSetLevel(0.0f);
        if (app.settings_.hud_size != 50 || app.settings_.hud_layout != 1 || !app.settings_.hud_label_colors) return 9872;
        app.settings_.hud_layout = 0; app.settings_.hud_label_colors = false; app.settings_.hud_size = 100;
        app.settings_.hud_pins.clear();
        const auto ram = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& row) { return row.id == Id::hud_pin && row.key == "ram"; });
        app.settingsToggle(*ram);
        if (app.settings_.hud_pins != std::vector<std::string>{"ram"}) return 2005;
        app.settingsToggle(*std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& row) { return row.id == Id::hud_pin && row.key == "ram"; }));
        if (!app.settings_.hud_pins.empty()) return 2006;
        app.closeSettingsPage();
        if (!app.revealSetting(Id::fps_limiter)) return 2010;
        app.settings_state_.choice = 1; app.settingsChoose(*find(Id::fps_limit_mode));
        if (app.settings_.fps_limit_mode != 1) return 2007;
        app.settings_.fps_limit_mode = 0;
        auto own = find(Id::fps_game_limit);
        if (own->key != target.key || own->choice != 0 || own->choices.size() != 12 || find(Id::fps_limit)->value != L"60 FPS") return 1996;
        app.settings_state_.choice = 4; // "45 FPS": like global, none, 30, 40, 45.
        app.settingsChoose(*own);
        if (own = find(Id::fps_game_limit); app.settings_.fps_game_limits[target.key] != 45 || own->value != L"45 FPS") return 1997;
        if (app.gameFpsLimit(target.key) != 45) return 1998;
        app.settings_state_.choice = 1; app.settingsChoose(*find(Id::fps_game_limit)); // None for this game.
        if (app.gameFpsLimit(target.key) != 0 || app.settings_.fps_game_limits.at(target.key) != 0) return 1999;
        app.settings_state_.choice = 0; app.settingsChoose(*find(Id::fps_game_limit)); // Like the global one again.
        if (app.gameFpsLimit(target.key) != 60 || !app.settings_.fps_game_limits.empty()) return 2000;
        app.notifications_.clear();
        if (!app.renderer_.captureForTest(captures / L"fps-limiter-settings.png", [&] { app.paint(); })) return 2001;
        app.settings_.fps_limiter = false;
        if (app.gameFpsLimit(target.key) != 0) return 2002; // Off: nothing is limited.
        app.settings_.game_fps = false; app.settings_.fps_graph = false;
        app.closeSettingsPage();
        app.screen_ = ScreenMode::shelves;
    }

    {
        // Przełącz grę: the games running beside the one in front rise from its button with their covers; the
        // first other game is chosen, Down walks back and out, B shuts the list, a row's click switches.
        if (app.gameOverlayOpen()) app.closeGameOverlay(false);
        foreground = target.window;
        app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1); // The game in front.
        app.trackSession(gameKey(game), game, {target.process});
        Game other{5101, L"Second fixture"}; other.install_directory = LR"(C:\Fixture\Second)";
        app.game_sessions_.try_emplace(gameKey(other), 0).first->second.observe(GameActivity::running, 1);
        app.trackSession(gameKey(other), other, {});
        Game paused{5102, L"Paused fixture"}; paused.install_directory = LR"(C:\Fixture\Paused)";
        {
            auto& session = app.game_sessions_.try_emplace(gameKey(paused), 0).first->second;
            session.observe(GameActivity::running, 1);
            app.trackSession(gameKey(paused), paused, {});
            app.game_sessions_.at(gameKey(paused)).freeze({GameProcess{51020, 1}});
            auto art = std::make_unique<CoverMessage>();
            art->key = gameKey(paused); art->generation = app.jobs_->generation.load(); art->bytes = pngFixture(40, 140, 220);
            app.onCover(std::move(art));
        }
        auto cover = std::make_unique<CoverMessage>();
        cover->key = target.key; cover->generation = app.jobs_->generation.load();
        cover->bytes = pngFixture(150, 48, 48);
        app.onCover(std::move(cover));
        if (!app.openGameOverlay(target)) return 61120;
        animate();
        app.overlay_snapshot_ = snapshot;
        int switch_index = -1;
        for (int i = 0; i < quick_menu::count(plugins, true); ++i)
            if (quick_menu::action(i, plugins, true) == quick_menu::Action::switch_game) switch_index = i;
        if (switch_index != 1) return 61121;
        app.overlay_selected_ = switch_index;
        app.overlayKey(VK_RETURN);
        // The game in front at the bottom; the others above it (one left running by the checks above too).
        const auto other_row = [&] {
            for (size_t i = 0; i < app.switcher_games_.size(); ++i) if (gameKey(app.switcher_games_[i]) == gameKey(other)) return static_cast<int>(i);
            return -1;
        }();
        if (!app.game_switcher_ || *app.game_switcher_ != 1 || app.switcher_games_.size() < 2 || gameKey(app.switcher_games_[0]) != target.key || other_row < 1) return 61122;
        { // A row without its cover in memory (let go while the game ran) asks for it instead of keeping the initial.
            std::lock_guard lock(app.jobs_->mutex);
            if (!app.jobs_->requested.contains(artRequestKey(other, CoverMessage::Kind::cover))) return 61129;
        }
        { // A suspended game: grey, with a pause mark; the one in front has a play mark.
            ViewContext context; app.gameSwitcherContext(context);
            const auto row = std::find_if(context.game_switcher.begin(), context.game_switcher.end(), [](const auto& r) { return r.name == L"Paused fixture"; });
            if (row == context.game_switcher.end() || !row->frozen || row->current || !context.game_switcher.front().current || context.game_switcher.front().frozen) return 61134;
        }
        app.game_memory_[target.key] = {5476083302ull, 3650722202ull}; app.game_memory_[gameKey(paused)] = {2147483648ull, 1610612736ull};
        animate(); // The focus circle glides onto Przełącz grę.
        if (!capture(L"game-guide-switcher.png")) return 61123;
        app.overlayKey(VK_DOWN);
        if (!app.game_switcher_ || *app.game_switcher_ != 0) return 61124;
        { // The highlight springs to the row instead of jumping.
            bool moved = false; app.animateMenuFocus(0.016f, moved);
            ViewContext context; app.gameSwitcherContext(context);
            if (!context.game_switcher_glide || !(*context.game_switcher_glide > 0.05f && *context.game_switcher_glide < 0.95f)) return 61135;
            for (int i = 0; i < 60; ++i) app.animateMenuFocus(0.016f, moved);
        }
        app.overlayKey(VK_DOWN);
        if (app.game_switcher_ || !app.gameOverlayOpen()) return 61125;
        app.overlayKey(VK_RETURN);
        app.overlayKey(VK_ESCAPE);
        if (app.game_switcher_ || !app.gameOverlayOpen()) return 61126;
        app.overlayKey(VK_RETURN);
        const auto view = app.drawerViewport();
        const auto row = quick_menu::switcher::row(view.width, view.height, quick_menu::center(view.width, 1, plugins, true), other_row, app.overlay_motion_.bar);
        const int switches = game_switches;
        bool focused_under_overlay = false; // Windows gives the foreground only while the overlay holds it.
        // With quick resume the game left behind is suspended only after the picked one has the foreground:
        // a suspended window in front would stall the launcher's input joined to it.
        std::string order;
        const auto saved_focus = app.quick_resume_.focus;
        const auto saved_suspend = app.quick_resume_.suspend;
        const bool saved_quick = app.settings_.quick_resume;
        app.settings_.quick_resume = true;
        app.quick_resume_.focus = [&](const auto&) { ++game_switches; focused_under_overlay = app.gameOverlayOpen(); order += 'f'; return true; };
        app.quick_resume_.suspend = [&](auto&) { order += 's'; return process_freeze::Result::denied; };
        app.overlayClick((row.left + 40) * view.scale, (row.top + 20) * view.scale);
        app.quick_resume_.focus = saved_focus; app.quick_resume_.suspend = saved_suspend; app.settings_.quick_resume = saved_quick;
        app.notifications_.clear();
        if (app.gameOverlayOpen() || app.game_switcher_ || game_switches != switches + 1 || !focused_under_overlay) return 61127;
        if (order.empty() || order.front() != 'f' || order.find('s') == std::string::npos) return 61128;
        // The pad: a row is picked on A's release, so the game brought forward never finds A held (games read
        // the pad whatever window is in front). The A that opened the list is no pick when it comes up.
        if (!app.openGameOverlay(target)) return 61130;
        app.overlay_selected_ = switch_index;
        pad.buttons = XINPUT_GAMEPAD_A; app.controller(pad);
        pad.buttons = 0; app.controller(pad);
        if (!app.game_switcher_ || !app.gameOverlayOpen()) return 61131;
        const int before_pad = game_switches;
        pad.buttons = XINPUT_GAMEPAD_A; app.controller(pad);
        if (!app.game_switcher_ || !app.gameOverlayOpen() || game_switches != before_pad) return 61132; // Held: nothing yet.
        pad.buttons = 0; app.controller(pad);
        if (app.game_switcher_ || app.gameOverlayOpen() || game_switches != before_pad + 1) return 61133;
        app.notifications_.clear();
        app.game_sessions_.erase(gameKey(other)); app.game_sessions_.erase(gameKey(paused));
    }

    {   // Razem over a game: its page at once, with what is done there; nothing covers the game beside it.
        app.game_sessions_.clear(); app.notifications_.clear(); app.panel_ = {};
        app.game_sessions_.try_emplace(gameKey(game), 0).first->second.observe(GameActivity::running, 1);
        app.trackSession(gameKey(game), game, {target.process});
        const auto kept = app.settings_;
        app.settings_.panel_combined = true; app.settings_.quick_resume = true; app.settings_.game_fps = true; app.settings_.input_hints = true;
        auto fake = std::make_unique<FakeDevices>();
        auto* devices = fake.get();
        devices->data.revision = 1;
        devices->data.audio[0].available = true; devices->data.audio[0].volume = 0.5f; devices->data.audio[0].endpoint = L"out1";
        devices->data.endpoints = {{L"out1", L"Głośniki", false, true}, {L"out2", L"Słuchawki", false, false}};
        devices->data.controllers = {{L"pad0", L"Xbox Wireless Controller", L"Bluetooth", devices::Picture::xbox}};
        auto saved_service = std::move(app.device_service_);
        app.device_service_ = std::move(fake);
        struct Recording final : clip_recorder::Recorder {
            clip_recorder::State state() const override { return clip_recorder::State::recording; }
            std::optional<std::filesystem::path> save(const std::filesystem::path&) override { return std::nullopt; }
        };
        app.clips_.recorder = std::make_shared<Recording>();
        foreground = target.window;
        if (!app.openGameOverlay(target)) return 28120;
        app.overlay_snapshot_ = snapshot;
        app.overlay_display_ = {3840, 2160, 120, true, display_mode::Vrr::on, {48, 120}};
        app.panel_.achievements_key = target.key;
        app.panel_.achievements.total = 42; app.panel_.achievements.unlocked = 39;
        app.panel_.achievements.items = {{"a", L"Pierwszy krok", L"Ukończ prolog bez utraty życia i znajdź wszystkie ukryte przejścia w pierwszej lokacji."}, {"b", L"Tajne", L"Nie zdradzaj"}, {"c", L"Kolekcjoner", L"Zbierz sto monet."}};
        app.panel_.achievements.items[0].global_percent = 62; app.panel_.achievements.items[1].hidden = true; app.panel_.achievements.items[1].global_percent = 14; app.panel_.achievements.items[2].global_percent = 3;
        app.next_popup_poll_ = 0; app.pollDevicePopup();
        app.drawerPageRepaint(); animate();
        const auto rowOf = [&](drawer_page::Id id) {
            for (size_t i = 0; i < app.drawer_page_.rows.size(); ++i) if (app.drawer_page_.rows[i].id == id) return static_cast<int>(i);
            return -1;
        };
        using drawer_page::Id;
        if (app.panelSection() != side_panel::Section::game || !app.panel_.games.empty()) return 28121; // One game: no card of it.
        if (app.panel_.rail < 0 || app.panel_.recent >= 0) return 28122; // On the game's icon: Up and Down go through the sections.
        app.overlayKey(VK_RIGHT);
        const auto* first = app.drawer_page_.focused();
        if (app.panel_.rail >= 0 || !first || first->id != Id::tools || first->actions != std::vector<Id>{Id::capture, Id::clip, Id::suspend, Id::close} || first->chosen != 0) return 28122;
        if (rowOf(Id::resume) >= 0 || rowOf(Id::close) >= 0 || rowOf(Id::volume) < 0 || rowOf(Id::achievements) < 0) return 28123;
        if (!capture(L"game-guide-panel.png")) return 28124;
        {
            ViewContext hints; app.overlayHints(hints);
            if (hints.hints.empty() || hints.hints.back().button != HintButton::back || hints.hints.back().label != L"Wróć do gry") return 28125;
        }
        {   // Zamknij asks first; going off it takes that back.
            for (int i = 0; i < 3; ++i) app.overlayKey(VK_RIGHT);
            app.overlayKey(VK_RETURN);
            if (!app.gameOverlayOpen() || app.drawer_page_asked_ != Id::close || app.drawer_page_.focused()->options.back() != L"Na pewno?" || !capture(L"game-guide-panel-close.png")) return 28154;
            app.overlayKey(VK_LEFT);
            if (app.drawer_page_asked_ != Id::note || app.drawer_page_.focused()->options.back() != L"Zamknij") return 28155;
            app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT);
        }
        app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT); // The last button stays; the way out is on the left.
        if (app.panel_.rail >= 0 || app.drawer_page_.focused()->chosen != 3) return 28126;
        app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT);
        if (app.panel_.rail < 0) return 28127;
        app.overlayKey(VK_RIGHT); app.overlayKey(VK_DOWN);
        if (!app.drawer_page_.focused() || app.drawer_page_.focused()->id != Id::volume) return 28128;
        app.overlayKey(VK_RIGHT);
        if (devices->actions.empty() || devices->actions.back().action != devices::Action::volume) return 28129;
        app.overlayKey(VK_DOWN); app.overlayKey(VK_RETURN); // What is left to earn; Back: the page, on the same row.
        if (app.drawer_page_.page != drawer_page::Page::achievements || app.drawer_page_.rows.size() != 3 || app.drawer_page_.rows[1].title != L"Ukryte osiągnięcie" || !app.drawer_page_.rows[1].text.empty()) return 28130;
        animate();
        if (!capture(L"game-guide-panel-achievements.png")) return 28131;
        app.overlayKey(VK_ESCAPE);
        if (app.drawer_page_.page != drawer_page::Page::game || !app.drawer_page_.focused() || app.drawer_page_.focused()->id != Id::achievements) return 28132;
        {   // The counter's level: Left and Right through it with a stop at the ends, A to the next one and round.
            using Level = AppSettings::HudLevel;
            const auto saved = app.settings_;
            app.settings_.hud_level = Level::off; app.drawerPageRepaint();
            app.drawer_page_.focus = rowOf(Id::fps);
            if (!app.drawer_page_.focused() || app.drawer_page_.focused()->options.size() != 5 || app.drawer_page_.focused()->chosen != 0) return 28136;
            app.overlayKey(VK_RIGHT); app.overlayKey(VK_RIGHT);
            if (app.settings_.hud_level != Level::compact || app.drawer_page_.focused()->id != Id::fps || app.drawer_page_.focused()->chosen != 2) return 28137;
            app.overlayKey(VK_LEFT);
            if (app.settings_.hud_level != Level::fps) return 28138;
            for (int i = 0; i < 2; ++i) app.overlayKey(VK_RETURN);
            if (app.settings_.hud_level != Level::full || rowOf(Id::counter) >= 0) return 28139;
            for (const auto& [language, name] : {std::pair{i18n::Language::pl, L"pl"}, {i18n::Language::de, L"de"}, {i18n::Language::es, L"es"}, {i18n::Language::fr, L"fr"}, {i18n::Language::pt_br, L"pt"}}) {
                i18n::setLanguage(language); app.drawerPageRepaint(); app.drawer_page_.focus = rowOf(Id::fps); animate();
                if (!capture((std::wstring(L"game-guide-panel-counter-") + name + L".png").c_str())) return 28140;
            }
            i18n::setLanguage(i18n::Language::pl);
            app.overlayKey(VK_RETURN); // Its own: what it shows is a row lower, in the counter's dialog.
            if (app.settings_.hud_level != Level::custom || rowOf(Id::counter) != rowOf(Id::fps) + 1) return 28142;
            app.overlayKey(VK_DOWN); app.overlayKey(VK_RETURN); animate();
            if (!app.hud_menu_ || !app.gameOverlayOpen() || !app.power_was_open_) return 28143;
            app.power_opened_at_ -= std::chrono::seconds(5); // Past its entrance, which the overlay itself draws.
            if (!capture(L"game-guide-panel-counter-options.png")) return 28153;
            app.overlayKey(VK_ESCAPE);
            if (app.hud_menu_ || !app.gameOverlayOpen() || !app.drawer_page_.focused() || app.drawer_page_.focused()->id != Id::counter) return 28144;
            app.overlayKey(VK_UP); app.overlayKey(VK_RETURN);
            if (app.settings_.hud_level != Level::off || rowOf(Id::counter) >= 0) return 28141;
            // The limit: none, 30, 60, and one's own with a slider under it, also when that comes to 60.
            app.settings_.fps_game_limits.erase(target.key); app.settings_.fps_limit = 0; app.panel_.own_limit.clear(); app.drawerPageRepaint();
            app.drawer_page_.focus = rowOf(Id::fps_limit);
            const auto limit = [&] { return app.gameFpsLimit(target.key); };
            if (app.drawer_page_.focused()->options.size() != 4 || app.drawer_page_.focused()->chosen != 0 || rowOf(Id::fps_own) >= 0) return 28145;
            app.overlayKey(VK_RIGHT); if (limit() != 30) return 28146;
            app.overlayKey(VK_RIGHT); if (limit() != 60 || rowOf(Id::fps_own) >= 0) return 28147;
            app.overlayKey(VK_RIGHT);
            if (limit() != 60 || app.drawer_page_.focused()->chosen != 3 || rowOf(Id::fps_own) != rowOf(Id::fps_limit) + 1) return 28148;
            app.overlayKey(VK_DOWN); app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT); app.overlayKey(VK_LEFT);
            if (limit() != 57 || app.drawer_page_.focused()->id != Id::fps_own) return 28149;
            animate();
            if (!capture(L"game-guide-panel-own-limit.png")) return 28150;
            {   // The mouse picks the pill it is on, in both rows.
                const auto pillOf = [&](Id id, int option) { return drawer_page::Layout{app.drawer_page_, 0, app.drawerViewport().height}.option(rowOf(id), option); };
                const auto strip = pillOf(Id::fps, 2);
                app.drawerPageClick((strip.left + strip.right) / 2, (strip.top + strip.bottom) / 2);
                if (app.settings_.hud_level != Level::compact || limit() != 57) return 28151;
                const auto thirty = pillOf(Id::fps_limit, 1); // The page may have moved to the row before.
                app.drawerPageClick((thirty.left + thirty.right) / 2, (thirty.top + thirty.bottom) / 2);
                if (limit() != 30 || rowOf(Id::fps_own) >= 0) return 28152;
            }
            app.settings_ = saved; app.drawerPageRepaint(); app.drawer_page_.focus = rowOf(Id::achievements); animate();
        }
        app.overlayKey(VK_RETURN, true);
        // The widgets that lead to a page open it over the game.
        app.panelShow(side_panel::Section::widgets);
        app.dashboardActivate(static_cast<int>(friends_layout::dashboard::Tile::audio)); app.next_popup_poll_ = 0; app.pollDevicePopup(); animate();
        if (!app.gameOverlayOpen() || app.panelSection() != side_panel::Section::audio || rowOf(Id::output) < 0) return 28133;
        app.overlayKey(VK_ESCAPE); animate();
        if (app.gameOverlayOpen()) return 28134;
        app.settings_.panel_combined = false; foreground = target.window;
        if (!app.openGameOverlay(target)) return 28135;
        selectWidgets(); app.overlayKey(VK_RETURN);
        for (const auto [tile, page] : {std::pair{friends_layout::dashboard::Tile::controllers, drawer_page::Page::controllers}, std::pair{friends_layout::dashboard::Tile::audio, drawer_page::Page::audio}}) {
            app.dashboardActivate(static_cast<int>(tile)); app.next_popup_poll_ = 0; app.pollDevicePopup(); animate();
            if (!app.gameOverlayOpen() || app.drawer_page_.page != page || app.drawer_page_.rows.empty()) return 28136;
            if (!capture(page == drawer_page::Page::audio ? L"game-guide-widgets-audio.png" : L"game-guide-widgets-pads.png")) return 28137;
            app.overlayKey(VK_ESCAPE);
            if (app.drawer_page_ || !app.friends_open_ || app.panel_.devices) return 28138;
        }
        app.dashboardActivate(static_cast<int>(friends_layout::dashboard::Tile::downloads)); // The launcher's page, the game again after it.
        if (app.gameOverlayOpen() || !app.overlay_return_ || app.screen_ == ScreenMode::shelves) return 28139;
        app.back(); app.tick();
        if (app.overlay_return_ || focused != target.window) return 28140;
        app.clips_.recorder.reset(); app.device_service_ = std::move(saved_service);
        app.settings_ = kept; app.game_sessions_.clear();
    }

    // Options remains a local shortcut in Launchme's main window, short and held.
    foreground = window;
    app.cards_.clear(); app.buildShelves(); app.showCategory(0);
    pad.buttons = 0; app.controller(pad);
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (!app.friends_open_ || app.gameOverlayOpen()) return 1889;
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (app.friends_open_) return 1890;
    // The main quick bar exposes Widgets as well.
    app.openQuick();
    int local_widgets = -1;
    for (int i = 0; i < quick_menu::count(plugins); ++i)
        if (quick_menu::action(i, plugins) == quick_menu::Action::widgets) local_widgets = i;
    if (local_widgets < 0) return 1891;
    app.quick_selected_ = local_widgets;
    app.quickAccept();
    if (!app.friends_open_ || app.quickOpen() || app.power_menu_ || app.gameOverlayOpen()) return 1892;
    app.closeFriends();
    app.pad_start_.update(true, GetTickCount64() - HoldGesture::threshold_ms - 1);
    pad.buttons = XINPUT_GAMEPAD_START; app.controller(pad);
    pad.buttons = 0; app.controller(pad);
    if (!app.devicesOpen() || app.device_state_.panel != devices::Panel::audio || app.friends_open_) return 1893;
    app.back();

    // A small real layered HWND, with a refused foreground request: pixels must
    // be presented BEFORE activation is attempted, and the window stays visible.
    // No real app is activated and the test never sends synthetic user input.
    OverlayWindow native;
    bool painted = false, requested = false, painted_before_activation = false;
    if (!native.create(false, [&](HWND w, UINT message, WPARAM p, LPARAM l) -> LRESULT {
        if (message == WM_PAINT) { painted = native.renderer().paintOverlay(ViewContext{}); return 0; }
        return DefWindowProcW(w, message, p, l);
    })) return 1824;
    const bool shown = native.show({0, 0, 64, 64}, true, [&](HWND) -> BOOL {
        requested = true; painted_before_activation = painted; return FALSE;
    });
    const bool visible = IsWindowVisible(native.handle()) != FALSE;
    const int alpha = native.renderer().overlayAlphaForTest(32, 32);
    native.hide();
    if (!shown || !visible || !requested || !painted_before_activation || alpha < 30 || alpha > 60) return 1825;
    // The compatible mode's plain layered window shows the same.
    OverlayWindow plain;
    if (!plain.create(false, [&](HWND w, UINT message, WPARAM p, LPARAM l) -> LRESULT {
        if (message == WM_PAINT) { painted = plain.renderer().paintOverlay(ViewContext{}); return 0; }
        return DefWindowProcW(w, message, p, l);
    }, false) || plain.composed()) return 1901;
    painted = false;
    const bool plain_shown = plain.show({0, 0, 64, 64}, false);
    const int plain_alpha = plain.renderer().overlayAlphaForTest(32, 32);
    plain.hide();
    if (!plain_shown || !painted || plain_alpha < 30 || plain_alpha > 60) return 1902;
    // A composed window whose frames Windows keeps refusing says so after a few, and one taken frame clears it.
    if (native.composed()) {
        native.show({0, 0, 64, 64}, false);
        native.renderer().refuse_composition_for_test = true;
        for (int i = 0; i < 3; ++i) { native.invalidate(); UpdateWindow(native.handle()); }
        const bool failed = native.renderer().compositionFailed();
        native.renderer().refuse_composition_for_test = false;
        native.invalidate(); UpdateWindow(native.handle());
        const bool recovered = !native.renderer().compositionFailed();
        native.hide();
        if (!failed || !recovered) return 1903;
    }
    // The launcher then opens it again in a plain window by itself; the setting asks for that one from the start.
    valid = true;
    foreground = target.window;
    app.settings_.guide_overlay = app.settings_.guide_menu = true;
    if (!app.openGameOverlay(target)) return 1904;
    if (app.game_overlay_->composed()) {
        app.game_overlay_->renderer().refuse_composition_for_test = true;
        for (int i = 0; i < 3; ++i) SendMessageW(app.game_overlay_->handle(), WM_PAINT, 0, 0);
        app.tickGameOverlay(app.overlay_tick_at_ + 16);
        if (!app.gameOverlayOpen() || app.game_overlay_->composed()) return 1905;
        app.closeGameOverlay(false);
        app.overlay_layered_ = false;
        if (!app.openGameOverlay(target) || !app.game_overlay_->composed()) return 1906;
        app.closeGameOverlay(false);
        app.settings_.overlay_compat = true;
        if (!app.openGameOverlay(target) || app.game_overlay_->composed()) return 1907;
        app.settings_.overlay_compat = false;
    }
    app.closeGameOverlay(false);
    app.settings_dirty_ = false;
    return 0;
}
