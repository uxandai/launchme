// Included after LauncherUiTest: "Pasek u góry" as the launcher's own tabs (src/app/main_tabs.cpp) on every layout that
// takes them, their pages, the category beside them, Więcej; and nothing at the top.
int LauncherUiTest::mainTabs(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 27600;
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

    using Layout = AppSettings::HomeLayout; using Top = AppSettings::HomeTop; using main_tabs::Tab;
    const auto at = [&](Tab tab) { const auto tabs = app.mainTabList(); return tabs[static_cast<size_t>(app.mainTabIndex())] == tab; };
    if (AppSettings{}.home_top != Top::tabs) return 27601; // As it comes.
    app.settings_.home_top = Top::categories;
    if (app.mainTabs() || app.mainTabsShown()) return 27601;
    int step = 27610;
    for (const auto& [layout, name] : {std::pair{Layout::psfive, L"psfive"}, std::pair{Layout::flix, L"flix"}, std::pair{Layout::shelves, L"mist"},
                                       std::pair{Layout::metro, L"metro"}, std::pair{Layout::strips, L"strips"}}) {
        app.settings_.home_layout = layout; app.settings_.home_top = Top::tabs;
        app.buildShelves(); app.showCategory(0); settle();
        if (!app.mainTabsShown() || !at(Tab::start) || app.homeTabsShown() || app.flixRailShown()) return step;
        if (!capture(std::wstring(L"tabs-") + name)) return step + 1;
        // LB/RB: the library, the settings, Więcej; nothing past the ends.
        app.homePage(-1); if (!at(Tab::start)) return step + 2;
        app.mainTabStep(1); settle(); if (app.screen_ != ScreenMode::library || !at(Tab::library)) return step + 3;
        app.mainTabStep(1); settle(); if (app.screen_ != ScreenMode::settings || !at(Tab::settings)) return step + 4;
        app.mainTabStep(1); settle(); if (app.screen_ != ScreenMode::shelves || !app.quick_open_ || !at(Tab::more)) return step + 5;
        app.mainTabStep(1); if (!at(Tab::more)) return step + 6;
        app.mainTabStep(-1); app.back(); settle(); if (!at(Tab::start) || app.quick_open_) return step + 7; // Back from a tab: the home.
        // Up past the tiles: the strip (the category first where it stands beside the tabs); Down returns.
        for (int i = 0; i < 6 && !app.mainTabsFocused(); ++i) app.changeCategory(-1);
        if (!app.mainTabsFocused()) return step + 8;
        app.navigate(-1); app.navigate(-1);
        if (app.main_tab_focus_ != (app.mainCategoryShown() ? main_tabs::picker_focus : 0)) return step + 9;
        if (app.mainCategoryShown()) { // The list of categories, from the side in every layout.
            app.accept(); settle();
            if (!app.category_menu_open_) return step + 10;
            if (layout == Layout::psfive && !capture(L"tabs-categories")) return step + 11;
            app.categoryMenuMove(1); app.categoryMenuAccept(); settle();
            if (app.category_menu_open_ || app.category_ == 0) return step + 12;
        }
        app.showCategory(0); app.mainTabFocus(1); app.changeCategory(1);
        if (app.mainTabsFocused()) return step + 13;
        app.mainTabFocus(1); app.accept(); settle(); // Enter on Biblioteka.
        if (app.screen_ != ScreenMode::library) return step + 14;
        app.back(); settle();
        if (app.screen_ != ScreenMode::shelves) return step + 15;
        step += 20;
    }
    // The pages under the strip, and the library's category as its filter.
    app.settings_.home_layout = Layout::psfive; app.buildShelves(); app.showCategory(0);
    app.mainTabGo(Tab::library); settle();
    if (!app.mainCategoryShown() || app.libraryTabs().size() < 2 || !capture(L"tabs-library")) return 27720;
    const auto before = app.libraryTabIndex(app.libraryTabs());
    app.mainCategoryStep(1); settle();
    if (app.libraryTabIndex(app.libraryTabs()) != before + 1 || !at(Tab::library)) return 27721;
    app.openSettings(); settle(); if (!capture(L"tabs-settings")) return 27722;
    app.openSettingsPage(settings_ui::Page::interface_details); if (app.mainTabsShown()) return 27723; // A page inside: Back first.
    app.closeSettingsPage(); app.mainTabGo(Tab::more); settle();
    app.mainMoreMove(1, 0); app.mainMoreMove(0, 1); settle();
    if (app.main_more_ != main_tabs::More::columns + 1 || !capture(L"tabs-more")) return 27724;
    app.mainMoreMove(0, 1); if (app.main_more_ != main_tabs::More::columns + 1) return 27725;
    app.mainMoreMove(0, -1); app.mainMoreMove(0, -1); if (!app.mainTabsFocused()) return 27726;
    app.changeCategory(1); if (app.mainTabsFocused() || !app.quick_open_) return 27727;
    { // A click on a tab and on a tile.
        const auto view = app.renderer_.viewport();
        const auto strip = app.mainTabsLayout();
        const auto tab = strip.tab(1);
        app.click((tab.left + tab.right) * 0.5f * view.scale, (tab.top + tab.bottom) * 0.5f * view.scale, false);
        if (app.screen_ != ScreenMode::library) return 27728;
        app.mainTabGo(Tab::more); settle();
        const auto tile = main_tabs::More{view.width, view.height}.tile(2); // Pobierania.
        app.click((tile.left + tile.right) * 0.5f * view.scale, (tile.top + tile.bottom) * 0.5f * view.scale, false);
        if (!app.downloadsOpen() || app.quick_open_ || app.mainTabsShown()) return 27729;
        app.back(); settle();
    }
    // Nothing at the top: no strip, the categories still change with LB/RB.
    app.settings_.home_top = Top::hidden; app.buildShelves(); app.showCategory(0); settle();
    app.homePage(1); settle();
    if (app.category_ != 1 || app.homeTabsShown() || app.mainTabsShown() || !capture(L"tabs-hidden")) return 27730;
    // XMB and Snitch keep their own menus.
    app.settings_.home_top = Top::tabs;
    for (const auto layout : {Layout::xmb, Layout::snitch, Layout::glassy}) { app.settings_.home_layout = layout; if (app.mainTabs() || app.homeCategoriesOff()) return 27731; }
    return 0;
}
