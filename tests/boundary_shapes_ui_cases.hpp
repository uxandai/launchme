// Actual navigation routes with a fake rumble sink; real settings picker and renderer.
int LauncherUiTest::boundaryAndShapes(HWND window) {
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 1400;
    int taps = 0;
    app.boundary_feedback_ = [&] { ++taps; };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    for (uint32_t i = 0; i < 18; ++i) {
        Game game{6000 + i, L"Shape fixture " + std::to_wstring(i)}; game.last_played = 100;
        library->games.push_back(game);
    }
    library->collections.push_back({L"Collection", {6000, 6001, 6002}});
    app.onLibrary(std::move(library));
    app.focusCard(app.cards_.size() - 1);
    app.navigate(1); // Keyboard/programmatic boundary must never rumble.
    if (taps) return 1401;
    app.controllerNavigate(1); app.controllerNavigate(1); app.controllerNavigate(1);
    if (taps != 1) return 1402;
    app.controllerNavigate(0); app.controllerNavigate(1);
    if (taps != 2) return 1403; // Release rearms the tap.
    app.controllerNavigate(-1); app.controllerNavigate(1);
    if (taps != 2) return 1404; // Normal motion, including arriving on the last item.
    app.controllerNavigate(1);
    if (taps != 3) return 1405;
    app.focusCard(0); app.controllerNavigate(0); app.controllerNavigate(-1);
    if (!app.category_menu_open_ || taps != 3) return 1406; // Opening a drawer is not a boundary.
    app.closeCategoryMenu(); app.openLibrary();
    app.focusCard(static_cast<size_t>(app.libraryColumns() - 1));
    app.controllerNavigate(1); app.controllerNavigate(1);
    if (taps != 4) return 1407; // Grid row edge, not just the last game in the entire library.
    app.library_controls_.options.view = library_view::View::list; app.applyLibraryOptions();
    app.focusCard(app.cards_.size() - 1); app.controllerNavigate(0);
    app.controllerNavigate(2); app.controllerNavigate(2);
    if (taps != 5) return 1408;
    for (const auto layout : {AppSettings::HomeLayout::xmb, AppSettings::HomeLayout::flix, AppSettings::HomeLayout::metro}) {
        app.settings_.home_layout = layout; app.buildShelves(); app.showCategory(0);
        if (app.xmbActive()) app.xmbFocus(app.xmb_top_.size() - 1, -1);
        else if (app.metroActive()) app.metroFocus(app.cards_.size() - 1); // The last page's last tile.
        else app.flixFocus(0, app.flix_rows_[0].count - 1);
        const int before = taps;
        app.controllerNavigate(0); app.controllerNavigate(1); app.controllerNavigate(1);
        if (taps != before + 1) return 1409;
    }
    app.openSettings(); app.settings_state_.selectCategory(0); app.buildSettingsRows();
    app.controllerNavigate(0); const int before = taps;
    app.controllerNavigate(-2); app.controllerNavigate(-2);
    if (taps != before + 1) return 1410;
    const int shape_row = studioOption(app, settings_ui::Id::tile_shape);
    if (shape_row < 0 || app.theme_.options[static_cast<size_t>(shape_row)].cards.size() != 3) return 1411;
    const auto capture = [&](const std::wstring& name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        app.notifications_.clear();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    if (!capture(L"settings-tile-shapes.png")) return 1412;
    if (app.settings_.tile_shape != AppSettings::TileShape::squircle) return 1413; // Only looking changes nothing.
    for (int choice = 0; choice < 3; ++choice) {
        app.themeChooseCard(studioOption(app, settings_ui::Id::tile_shape), choice);
        if (app.settings_.tile_shape != static_cast<AppSettings::TileShape>(choice)) return 1414;
        app.saveSettings();
        if (loadAppSettings().tile_shape != app.settings_.tile_shape) return 1415;
        app.themeStudio(false);
        while (app.settingsOpen()) app.back();
        for (const auto layout : {AppSettings::HomeLayout::shelves, AppSettings::HomeLayout::xmb, AppSettings::HomeLayout::flix, AppSettings::HomeLayout::metro}) {
            app.settings_.home_layout = layout; app.buildShelves(); app.showCategory(0); app.focusCard(0);
            // Fixture artwork exercises clipping as well as outlines and shadows.
            for (size_t i = 0; i < app.cards_.size(); ++i) {
                app.renderer_.setCover(i, pngFixture(80, 48, 48), {});
                app.renderer_.setPoster(i, shareImage(pngFixture(80, 48, 72)));
                app.cards_[i].cover_opacity = 1;
            }
            for (int i = 0; i < 35; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
            if (!capture(L"tiles-" + std::to_wstring(choice) + L"-layout-" + std::to_wstring(static_cast<int>(layout)) + L".png")) return 1416;
        }
    }
    app.themeChooseCard(studioOption(app, settings_ui::Id::tile_shape), static_cast<int>(AppSettings::TileShape::squircle));
    // A switch of the studio: off or on by default as said, saved like the others.
    const auto flips = [&](settings_ui::Id id, bool AppSettings::*field, bool initially) {
        const int row = studioOption(app, id);
        if (row < 0 || app.theme_.options[static_cast<size_t>(row)].kind != theme_ui::Kind::toggle ||
            app.theme_.options[static_cast<size_t>(row)].on != initially || app.settings_.*field != initially) return false;
        for (const bool on : {!initially, initially}) {
            app.themeToggle(studioOption(app, id)); app.saveSettings();
            if (app.settings_.*field != on || app.theme_.options[static_cast<size_t>(app.theme_.row)].on != on || loadAppSettings().*field != on) return false;
        }
        return true;
    };
    if (!flips(settings_ui::Id::panel_borders, &AppSettings::panel_borders, false) || app.theme_.current() != theme_ui::Tab::screens) return 1417;
    if (!flips(settings_ui::Id::console_colors, &AppSettings::console_colors, true) || app.theme_.current() != theme_ui::Tab::tiles) return 1421;
    {
        // Efekt szkła: a 5% step from 70%, saved.
        const int glass = studioOption(app, settings_ui::Id::glass);
        if (glass < 0 || app.theme_.current() != theme_ui::Tab::backdrop) return 1426;
        app.themeStudioKey(VK_LEFT, false); app.saveSettings();
        if (std::abs(app.settings_.glass - 0.65f) > 0.001f || std::abs(loadAppSettings().glass - 0.65f) > 0.001f ||
            app.theme_.options[static_cast<size_t>(studioOption(app, settings_ui::Id::glass))].value != L"65%") return 1425;
        app.settings_.glass = AppSettings{}.glass; app.settingsChanged(); app.saveSettings();
    }
    app.themeStudio(false);
    return 0;
}
