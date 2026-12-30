// Included after LauncherUiTest: the counter over a game. Each level drawn on a game's picture, the looks (corner,
// colour, background, size), its settings page in both faces, the level in the game's page and in the counter's dialog.
// Nothing measures here: the numbers are made up. Captures: hud-*.png.
int LauncherUiTest::performanceHud(HWND window) {
    using Level = AppSettings::HudLevel;
    using Corner = AppSettings::HudCorner;
    using namespace settings_ui;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false; app.settings_.tour_done = true;
    if (!app.renderer_.initialize(window)) return 63000;
    Game game{63001, L"Gra testowa"}; game.installed = true; game.last_played = 100;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1; library->games = {game};
    app.onLibrary(std::move(library));
    wchar_t folder[4096]{};
    const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const bool captures = count && count < 4096;
    const auto path = [&](const std::wstring& name) { return std::filesystem::path(folder) / name; };

    auto& settings = app.settings_;
#ifndef __linux__ // On Linux the game draws its own counter through MangoHud.
    // ---- Over the game.
    OverlayWindow hud;
    if (!hud.create(true, [](HWND w, UINT m, WPARAM p, LPARAM l) { return DefWindowProcW(w, m, p, l); })) return 63001;
    SetWindowPos(hud.handle(), nullptr, 0, 0, 1280, 720, SWP_NOACTIVATE | SWP_NOZORDER); // Remains hidden.
    ImageBytes scene;
    {
        image_codec::Image picture; picture.width = 640; picture.height = 360; picture.pixels.resize(640 * 360 * 4);
        for (uint32_t y = 0; y < 360; ++y) for (uint32_t x = 0; x < 640; ++x) { // A bright sky over a dark ground.
            auto* pixel = picture.pixels.data() + (y * 640 + x) * 4;
            const bool ground = y > 210 + (x * 7 % 640) / 12;
            pixel[0] = static_cast<uint8_t>(ground ? 46 : 214 - y / 4); pixel[1] = static_cast<uint8_t>(ground ? 58 : 176 - y / 5);
            pixel[2] = static_cast<uint8_t>(ground ? 40 : 120 + y / 4); pixel[3] = 255;
        }
        scene = shareImage(image_codec::encodePng(picture));
    }
    sensors::Reading readings;
    readings.sampled = true; readings.cpu = 61; readings.gpu = 72; readings.cpu_load = 34; readings.gpu_load = 97;
    readings.ram_used = 15'300; readings.ram_total = 32'768; readings.vram_used = 9'200; readings.vram_total = 12'288;
    game_fps::Reading frames;
    frames.status = game_fps::Status::ready; frames.fps = 117; frames.low = 83; frames.frametime_ms = 8.5; frames.frametime_max_ms = 21.4;
    for (int i = 0; i < 96; ++i) frames.graph.push_back(i % 37 == 20 ? 38.0f : 8.0f + static_cast<float>(i * 7 % 5) * 0.4f);
    const auto context = [&] {
        ViewContext view;
        app.hudContext(view);
        view.game_fps = frames; view.dashboard.sensors = readings; view.scene_for_test = scene;
        return view;
    };
    const auto shot = [&](const std::wstring& name) {
        if (!captures) return true;
        const auto view = context();
        return hud.renderer().captureForTest(path(name), [&] { hud.renderer().paintHud(view); });
    };
    for (const auto& [level, name] : {std::pair{Level::fps, L"fps"}, {Level::compact, L"compact"}, {Level::full, L"full"}}) {
        app.setHudLevel(level);
        const auto view = context();
        if (!view.fps_widget || !view.hud_shown || view.hud_pins.empty() || view.hud_pins.front() != "fps") return 63002;
        if (settings.game_fps || !settings.hud_pins.empty()) return 63003; // The detailed settings are left alone.
        if (!shot(std::wstring(L"hud-level-") + name + L".png")) return 63004;
    }
    frames.shown = 233; // Lossless Scaling's frames between the game's own: a number of their own.
    for (const bool strip : {false, true}) {
        app.setHudLevel(strip ? Level::compact : Level::full);
        if (!shot(strip ? L"hud-generated-compact.png" : L"hud-generated-full.png")) return 63011;
    }
    frames.shown = 0;
    settings.hud_text_rgb = 0; settings.hud_background = 0; settings.hud_corner = Corner::top_right;
    if (!shot(L"hud-look-accent-clear-right.png")) return 63005;
    settings.hud_text_rgb = 0xF5C542; settings.hud_background = 100; settings.hud_corner = Corner::bottom_right; settings.hud_size = 150;
    if (!shot(L"hud-look-gold-solid-150.png")) return 63006;
    app.setHudLevel(Level::compact); settings.hud_corner = Corner::bottom_left; settings.hud_size = 50; settings.hud_text_rgb = AppSettings::hud_white; settings.hud_background = 62;
    readings.cpu.reset(); // No sensor: no line for it.
    if (!shot(L"hud-look-compact-50-no-cpu.png")) return 63007;
    readings.cpu = 61; settings.hud_size = 100; settings.hud_corner = Corner::top_left;
    app.setHudLevel(Level::custom); // With nothing chosen before it starts from the FPS.
    if (!settings.game_fps || !settings.hud_enabled || settings.hud_pins != std::vector<std::string>{"fps"}) return 63008;
    settings.hud_pins = {"fps", "gpu", "ram"}; settings.hud_label_colors = true; settings.fps_graph = true;
    if (!shot(L"hud-level-custom.png")) return 63009;
    app.setHudLevel(Level::off);
    if (context().fps_widget || context().hud_shown || !settings.game_fps || settings.hud_pins.size() != 3) return 63010;

#endif
    // ---- Settings.
    const auto capture = [&](const std::wstring& name) {
        if (!captures) { app.paint(); return true; }
        app.settings_motion_.valid = false; app.notifications_.clear();
        return app.renderer_.captureForTest(path(name), [&] { app.paint(); });
    };
    const auto find = [&](Id id) {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i) if (app.settings_rows_[i].id == id) return static_cast<int>(i);
        return -1;
    };
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(Category::gaming)); app.buildSettingsRows();
    if (!app.revealSetting(Id::hud_level) || !app.settings_state_.at(Page::hud)) return 63011;
    if (app.settings_rows_.empty() || app.settings_rows_.front().id != Id::hud_level || app.settings_rows_.front().choices.size() != 5 ||
        find(Id::hud_text_color) < 0 || find(Id::hud_background) < 0 || find(Id::hud_corner) < 0 || find(Id::hud_size) < 0 ||
        find(Id::game_fps) >= 0 || find(Id::hud_pin) >= 0) return 63012;
    if (!capture(L"hud-settings-tv-off.png")) return 63013;
    const auto choose = [&](Id id, int choice) {
        if (!app.revealSetting(id)) return false;
        const auto row = app.settings_rows_[static_cast<size_t>(find(id))];
        app.settings_state_.editing = true; app.settings_state_.choice = choice; app.settingsChoose(row);
        return !app.settings_state_.editing;
    };
    if (!choose(Id::hud_level, static_cast<int>(Level::full)) || settings.hud_level != Level::full) return 63014;
    if (!choose(Id::hud_corner, 1) || settings.hud_corner != Corner::top_right) return 63015;
    if (!choose(Id::hud_text_color, 1) || settings.hud_text_rgb) return 63016;
    if (!app.revealSetting(Id::hud_background)) return 63017;
    app.settingsSetLevel(0.35f);
    if (settings.hud_background != 35) return 63018;
    if (!app.revealSetting(Id::hud_size)) return 63019;
    app.settingsSetLevel(1);
    if (settings.hud_size != 150) return 63020;
    app.settings_state_.editing = true; app.settingsAdjust(-1); app.settings_state_.editing = false;
    if (settings.hud_size != 140) return 63021; // Ten percent a step.
    if (!app.revealSetting(Id::hud_level) || !capture(L"hud-settings-tv-full.png")) return 63022;
    settings.hud_text_rgb = 0x123456; app.buildSettingsRows(); // By hand, in the file.
    if (app.settings_rows_[static_cast<size_t>(find(Id::hud_text_color))].choices.back().color != 0x123456) return 63023;
    settings.hud_text_rgb = AppSettings::hud_white; settings.hud_background = 62; settings.hud_size = 100;
    if (!choose(Id::hud_level, static_cast<int>(Level::custom)) || find(Id::game_fps) < 0 || find(Id::hud_pin) < 0 || find(Id::hud_layout) < 0) return 63024;
#ifdef __linux__
    if (!app.revealSetting(Id::hud_load)) return 63036;
    const auto index = find(Id::hud_load);
    if (index < 0 || std::count_if(app.settings_rows_.begin(), app.settings_rows_.end(),
            [](const Row& row) { return row.id == Id::hud_load; }) != 2) return 63037;
    const auto load = app.settings_rows_[index];
    settings.hud_pins.clear();
    settings.game_fps = false;
    if (load.key != "cpu" || !app.settingsExtraToggle(load)) return 63038;
    const auto look = app.gameHudLook(game, nullptr);
    if (!look.shown || !look.cpu_load || look.gpu_load || !look.pins.empty()) return 63039;
    app.toggleHudPin("gpu");
    app.buildSettingsRows();
    if (!settings.hud_gpu_load || !capture(L"hud-linux-loads.png")) return 63040;
    app.toggleHudPin("cpu");
    if (!app.settingsExtraToggle(load) || settings.hud_cpu_load || settings.hud_pins != std::vector<std::string>{"gpu"}) return 63041;
    settings.game_fps = true;
    app.buildSettingsRows();
#endif
    if (!capture(L"hud-settings-tv-custom.png")) return 63025;
    if (!app.revealSetting(Id::hud_label_colors) || !capture(L"hud-settings-tv-custom-end.png")) return 63026;
    app.desktop_mode_ = true;
    if (!app.revealSetting(Id::hud_level) || !capture(L"hud-settings-desktop-custom.png")) return 63027;
    settings.hud_corner = Corner::top_left;
    if (!choose(Id::hud_level, static_cast<int>(Level::compact)) || !capture(L"hud-settings-desktop-compact.png")) return 63028;
    app.closeSettingsPage(); app.buildSettingsRows();
    if (!capture(L"hud-settings-desktop-list.png")) return 63029;
    app.desktop_mode_ = false; app.buildSettingsRows();
    if (!capture(L"hud-settings-tv-list.png")) return 63030;

    // ---- The counter's dialog: the level first, the rows of the custom level only there.
    using HudAction = Launcher::HudAction;
    const auto rows = [&](HudAction action) {
        return std::count_if(app.hud_menu_rows_.begin(), app.hud_menu_rows_.end(), [&](const auto& row) { return row.action == action; });
    };
    const auto dialog = [&](const wchar_t* name) {
        app.openHudMenu();
        app.power_was_open_ = true; app.power_opened_at_ = std::chrono::steady_clock::now() - std::chrono::seconds(5); // Past its entrance.
        const bool drawn = capture(name);
        app.closePowerMenu();
        return drawn;
    };
    app.setHudLevel(Level::compact);
    if (!dialog(L"hud-dialog-compact.png")) return 63034;
    app.setHudLevel(Level::custom);
    if (!dialog(L"hud-dialog-custom.png")) return 63035;
    app.setHudLevel(Level::compact); app.buildHudMenu();
    if (app.hud_menu_rows_.empty() || app.hud_menu_rows_.front().action != HudAction::level || rows(HudAction::pin) || rows(HudAction::master) || rows(HudAction::size) != 1) return 63031;
    app.setHudLevel(Level::off); app.buildHudMenu();
    if (rows(HudAction::size)) return 63032;
    app.setHudLevel(Level::custom); app.buildHudMenu();
    if (rows(HudAction::pin) != 5 || rows(HudAction::master) != 1) return 63033;
    return 0;
}
