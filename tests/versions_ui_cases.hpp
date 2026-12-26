// Ustawienia → Biblioteka → Łącz wersje tej samej gry: Steam, GOG and a console copy as one tile;
// Zmień wersję beside Graj (desktop pane, Szczegóły) picks the copy and the tile switches to it.
// Połącz z inną grą (the game's menu): two titles the matching keeps apart (a GOG game and a Switch ROM of its
// HD remaster) become one tile; Rozłącz gry splits them again.
int LauncherUiTest::versionMerge(HWND window) {
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false;
    if (!app.renderer_.initialize(window)) return 9370;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[32768]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, static_cast<DWORD>(std::size(folder)))) return true;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    Game steam{620, L"Portal 2"};
    Game gog; gog.name = L"PORTAL 2"; gog.kind = GameKind::store; gog.source = GameSource::gog; gog.source_id = "p2"; gog.installed = true;
    Game rom; rom.name = L"Portal 2"; rom.kind = GameKind::nonsteam; rom.source = GameSource::custom; rom.platform = L"SNES";
    rom.app_id = 0x9123u; rom.shortcut_id = (uint64_t(rom.app_id) << 32) | 0x02000000ULL; rom.rom = L"C:\\roms\\Portal 2.sfc"; rom.installed = true;
    Game sword; sword.name = L"The Legend of Zelda: Skyward Sword"; sword.kind = GameKind::store; sword.source = GameSource::gog; sword.source_id = "ss";
    sword.installed = true;
    Game sword_hd = rom; sword_hd.name = L"The Legend of Zelda: Skyward Sword HD"; sword_hd.platform = L"Switch"; sword_hd.app_id = 0x9124u;
    sword_hd.shortcut_id = (uint64_t(sword_hd.app_id) << 32) | 0x02000000ULL; sword_hd.rom = L"C:\\roms\\Skyward Sword HD.nsp";
    app.settings_.enabled_pc_sources.insert("gog"); app.store_library_ = {gog, sword}; app.custom_library_ = {rom, sword_hd};
    auto library = std::make_unique<LibraryMessage>(); library->account = 11; library->games = {steam};
    app.onLibrary(std::move(library));
    const auto portals = [&] {
        std::vector<Game> found;
        for (const auto& card : app.cards_) if (isGame(card.game) && foldGameTitle(card.game.name) == L"portal 2") found.push_back(card.game);
        return found;
    };
    app.openLibrary();
    if (portals().size() != 1 || portals()[0].version_group.empty() || !app.versions_.find(portals()[0]) || app.versions_.find(portals()[0])->size() != 3) {
        std::cerr << "Merged tiles: " << portals().size() << '\n';
        return 9371;
    }
    // Off: every copy is its own tile.
    app.settings_.merge_versions = false; app.buildShelves(); app.openLibrary();
    if (portals().size() != 3 || app.versions_.find(rom)) return 9372;
    app.settings_.merge_versions = true; app.buildShelves();

    // The desktop pane: Zmień wersję between Graj and the star, by mouse and by keys.
    app.desktop_mode_ = true; app.screen_ = ScreenMode::shelves; app.buildDesktopSidebar(); app.rebuildCards(true);
    const auto tile = std::find_if(app.cards_.begin(), app.cards_.end(), [](const GameCard& c) { return !c.game.version_group.empty(); });
    if (tile == app.cards_.end()) return 9373;
    app.selected_ = static_cast<size_t>(tile - app.cards_.begin());
    const auto group = tile->game.version_group;
    const auto shown = gameKey(tile->game);
    if (!app.desktopLayout().versions) return 9373;
    app.desktop_zone_ = 2; app.desktop_pane_focus_ = 0; app.desktopMove(1, 0, false);
    if (app.desktop_pane_focus_ != desktop_ui::Layout::pane_versions_focus) return 9374;
    app.desktopMove(1, 0, false);
    if (app.desktop_pane_focus_ != 1) return 9374; // The star next.
    app.desktopMove(-1, 0, false); app.desktopMove(0, 1, false);
    if (app.desktop_pane_focus_ != 4) return 9374; // Down: the quick action under it.
    app.desktopMove(0, -1, false);
    if (app.desktop_pane_focus_ != desktop_ui::Layout::pane_versions_focus) return 9374; // Up: back to it.
    if (!capture(L"versions-desktop-pane.png")) return 9380;
    app.desktopActivate({desktop_ui::Target::pane_versions, 0});
    auto& ui = app.library_dialog_;
    if (!app.libraryDialogOpen() || ui.versions.size() != 3 || !ui.remember || ui.focus < 0 || gameKey(ui.versions[static_cast<size_t>(ui.focus)]) != shown) return 9375;
    const auto snes = std::find_if(ui.versions.begin(), ui.versions.end(), [](const Game& g) { return versions::emulatedCopy(g); });
    if (snes == ui.versions.end()) return 9375;
    ui.focus = static_cast<int>(snes - ui.versions.begin());
    // The logos the badge worker would load (shipped, or this PC's cache for the capture; never fetched here):
    // the picker shows them, names otherwise.
    wchar_t local[32768]{};
    const std::filesystem::path logo_cache = GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)))
        ? std::filesystem::path(local) / L"Launchme" / L"platforms" : std::filesystem::path{};
    for (const auto* platform : {L"Steam", L"GOG", L"SNES"})
        if (const auto logo = platformLogoCached(platform, logo_cache); !logo.empty()) app.renderer_.setPlatformBadge(platform, logo);
    if (!capture(L"versions-desktop-picker.png")) return 9381;
    app.libraryDialogKey(VK_RETURN, false);
    if (app.libraryDialogOpen() || app.pending_launch_ || app.library_state_.preferred_versions[group] != gameKey(rom)) return 9376;
    if (app.selected_ >= app.cards_.size() || app.cards_[app.selected_].game.version_group != group || app.cards_[app.selected_].game.platform != L"SNES" ||
        activePlatformName(app.cards_[app.selected_].game) != L"SNES") return 9376; // The tile names the picked copy's console.
    if (!capture(L"versions-desktop-switched.png")) return 9382;

    // Tryb TV: Szczegóły put Zmień wersję right after Graj; the choice is the tile's.
    app.desktop_mode_ = false; app.openLibrary();
    if (portals().size() != 1 || portals()[0].platform != L"SNES") return 9377;
    app.openDetails(portals()[0]);
    const auto view = app.renderer_.viewport();
    const auto buttons = details_layout::Layout{view.width, view.height}.buttons(app.detailsActions());
    if (buttons.size() < 2 || buttons[1].kind != details_layout::Kind::versions || buttons[1].action != app.versionsDetailAction()) return 9377;
    if (!capture(L"versions-tv-details.png")) return 9383;
    app.detail_action_ = app.versionsDetailAction(); app.launch();
    if (!app.libraryDialogOpen() || ui.versions.size() != 3) return 9378;
    const auto pc = std::find_if(ui.versions.begin(), ui.versions.end(), [](const Game& g) { return g.source == GameSource::steam; });
    if (pc == ui.versions.end()) return 9378;
    ui.focus = static_cast<int>(pc - ui.versions.begin());
    if (!capture(L"versions-tv-picker.png")) return 9384;
    app.libraryDialogKey(VK_RETURN, false);
    if (app.libraryDialogOpen() || app.detail_games_.empty() || app.detail_games_[0].source != GameSource::steam ||
        app.library_state_.preferred_versions[group] != gameKey(steam)) return 9378;
    app.back(); app.openLibrary();
    if (portals().size() != 1 || portals()[0].source != GameSource::steam || activePlatformName(portals()[0]) != L"Steam") return 9379;

    // ---- Rozdziel: a copy joined by itself is taken out, for good; joining it by hand brings it back.
    app.openMergeDialog(portals()[0]);
    const auto splits = std::count_if(ui.rows.begin(), ui.rows.end(), [](const auto& row) { return row.key.starts_with("@split:"); });
    if (splits != 2 || !ui.rows[0].key.starts_with("@split:")) return 9395;
    if (!capture(L"versions-tv-split.png")) return 9396;
    const auto apart = ui.rows[0].key.substr(7);
    ui.focus = 0; app.libraryDialogKey(VK_RETURN, false);
    if (app.libraryDialogOpen() || portals().size() != 2 || !app.settings_.split_games.contains(apart) || !app.library_state_.merged_games.empty()) return 9397;
    app.openMergeDialog(*std::find_if(app.public_library_.begin(), app.public_library_.end(), [&](const Game& g) { return gameKey(g) == apart; }));
    const auto back = std::find_if(ui.rows.begin(), ui.rows.end(), [&](const auto& row) { return row.key == gameKey(steam); });
    if (back == ui.rows.end()) return 9398;
    ui.focus = static_cast<int>(back - ui.rows.begin()); app.libraryDialogKey(VK_RETURN, false);
    if (!app.settings_.split_games.empty() || app.library_state_.merged_games.empty() || portals().size() != 1) return 9399;
    app.library_state_.merged_games.clear(); app.indexVersions(); app.rebuildCards(true);

    // ---- Połącz z inną grą: the game's menu, its similar titles first, one tile; Rozłącz gry.
    const auto swords = [&] {
        std::vector<size_t> found;
        for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].game.name.find(L"Skyward") != std::wstring::npos) found.push_back(i);
        return found;
    };
    if (swords().size() != 2 || app.versions_.find(sword)) return 9385;
    app.selected_ = swords()[0];
    const auto menu = app.menuRows();
    if (!menu.merge || !context_menu::offered(context_menu::Item::merge, menu)) return 9386;
    app.openContextMenu(); app.menu_selected_ = menuRowOf(app, context_menu::Item::merge); app.menuAccept();
    const auto first = app.cards_[swords()[0]].game;
    const auto& other = gameKey(first) == gameKey(sword) ? sword_hd : sword;
    if (!app.libraryDialogOpen() || ui.page != library_manager_ui::Page::merge || ui.rows.empty() || ui.rows[0].key != gameKey(other) ||
        std::any_of(ui.rows.begin(), ui.rows.end(), [&](const auto& row) { return row.key == gameKey(first) || row.title == L"Portal 2"; })) return 9387;
    for (int i = 0; i < 20; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"versions-tv-merge.png")) return 9388;
    // Typed: any title, the search's matches.
    for (const wchar_t c : std::wstring(L"portal")) { ui.focus = -2; app.collectionDialogEdit(c); }
    if (ui.rows.empty() || foldGameTitle(ui.rows[0].title) != L"portal 2") return 9389;
    ui.input.clear(); app.rebuildCollectionDialog(); ui.focus = 0;
    app.libraryDialogKey(VK_RETURN, false);
    if (app.libraryDialogOpen() || app.library_state_.merged_games.size() != 1 || !app.versions_.find(sword) ||
        app.versions_.find(sword)->size() != 2 || !app.versions_.linked(sword_hd) || swords().size() != 1) return 9390;
    if (portals().size() != 1) return 9390; // The others stay as they were.
    // Saved and read back the same.
    app.saveLibraryPreferences();
    // Again: Rozłącz gry first.
    app.openMergeDialog(app.cards_[swords()[0]].game);
    if (!app.libraryDialogOpen() || ui.rows.empty() || ui.rows[0].key != "@unmerge") return 9391;
    // The desktop window: merge is directly in the game's menu.
    app.desktop_mode_ = true; app.rebuildCards(true);
    app.selected_ = swords()[0];
    app.desktopOpenGameMenu(120, 120, false);
    if (!app.desktop_menu_) return 10958;
    const auto items = app.desktop_menu_->items;
    app.desktopCloseMenu();
    if (std::none_of(items.begin(), items.end(), [](const auto& item) { return item.action == desktop_ui::Action::merge; }) ||
        std::any_of(items.begin(), items.end(), [](const auto& item) { return item.label == tr(L"Edytuj metadane…"); })) return 9392;
    if (!capture(L"versions-desktop-merge.png")) return 9393;
    ui.focus = 0; app.libraryDialogKey(VK_RETURN, false);
    app.desktop_mode_ = false; app.openLibrary();
    if (app.libraryDialogOpen() || !app.library_state_.merged_games.empty() || app.versions_.find(sword) || swords().size() != 2) return 9394;
    // A disc serial identifies the release, not a row in the hand-added games file.
    app.settings_.show_emulation = true;
    app.settings_.merge_versions = false;
    std::vector<Game> discs;
    for (const auto* console : {L"PS2", L"PS1", L"PSP", L"PS3"}) {
        Game disc = rom; disc.platform = console; disc.source_id = "SLES-50000";
        disc.name = L"TimeSplitters"; disc.rom = L"C:\\roms\\game.iso";
        app.openLaunchEditor(disc);
        if (!app.custom_editor_.open || !app.custom_editor_.general_offered ||
            app.custom_editor_.flags_key != gameKey(disc) || !app.canExclude(disc)) return 10959;
        app.closeCustomEditor();
    }
    for (int i = 0; i < 3; ++i) {
        Game disc = rom; disc.platform = L"PS2"; disc.name = L"TimeSplitters " + std::to_wstring(i);
        disc.source_id = "SLES-5000" + std::to_string(i);
        disc.app_id += 300 + i; disc.shortcut_id += 300 + i;
        disc.rom = L"C:\\roms\\" + disc.name + L".iso";
        discs.push_back(disc);
        app.custom_library_.push_back(disc);
    }
    app.desktop_mode_ = true; app.screen_ = ScreenMode::shelves;
    app.buildShelves(); app.desktopShowSection("console:PS2");
    if (app.cards_.size() != 3 || app.desktopSearchScope() != L"PS2") return 10960;
    app.desktopSearchFocus(true); app.desktop_query_ = L"Time"; app.desktop_caret_ = 0;
    app.desktopKey(VK_BACK, false);
    if (app.desktop_section_ != "all" || app.desktop_query_ != L"Time" || !app.desktop_search_focus_) return 10961;
    app.desktop_query_.clear(); app.desktop_caret_ = 0;
    app.desktopShowSection("console:PS2");
    app.desktop_marked_.insert(app.desktop_keys_.begin(), app.desktop_keys_.end());
    for (int i = 0; i < 16; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"desktop-ps2-selection.png")) return 10962;
    app.desktopOpenGameMenu(120, 120, false);
    if (!app.desktop_menu_ || app.desktop_menu_->games.size() != 3) return 10963;
    for (const auto action : {desktop_ui::Action::merge, desktop_ui::Action::hide, desktop_ui::Action::exclude})
        if (std::none_of(app.desktop_menu_->items.begin(), app.desktop_menu_->items.end(),
                         [&](const auto& item) { return item.action == action; })) return 10964;
    app.desktopCloseMenu();
    app.desktopActivate({desktop_ui::Target::bulk, desktop_ui::Layout::bulk_merge});
    if (app.cards_.size() != 1 || app.cards_[0].game.version_group.empty() || !app.desktop_marked_.empty() ||
        !app.versions_.find(discs[0]) || app.versions_.find(discs[0])->size() != 3) return 10965;
    app.desktop_mode_ = false;
    app.openPlatform(L"PS2");
    if (app.cards_.size() != 1 || app.cards_[0].game.version_group.empty()) return 10966;
    app.openMergeDialog(app.cards_[0].game); app.mergeDialogAccept("@unmerge");
    if (app.cards_.size() != 2) return 10967;
    app.openMergeDialog(app.cards_[0].game); app.mergeDialogAccept(gameKey(app.cards_[1].game));
    if (app.cards_.size() != 1) return 10968;
    app.desktop_mode_ = true; app.screen_ = ScreenMode::shelves; app.buildShelves(); app.rebuildCards(true);
    app.desktopBatch(desktop_ui::Action::exclude, discs);
    if (!app.exit_prompt_ || app.exclude_selection_.size() != 3) return 10969;
    app.exit_prompt_ = 2; app.exitPromptAccept();
    if (!app.library_state_.excluded_games.empty()) return 10970;
    app.desktopBatch(desktop_ui::Action::hide, discs);
    for (const auto& disc : discs) if (!app.locallyHidden(disc)) return 10971;
    app.desktopBatch(desktop_ui::Action::hide, discs);
    for (const auto& disc : discs) if (app.locallyHidden(disc)) return 10972;
    app.desktopBatch(desktop_ui::Action::exclude, discs);
    app.exit_prompt_ = 0; app.exitPromptAccept();
    for (const auto& disc : discs) if (!app.excludedGame(disc)) return 10973;

    // The global and per-source grids must use the chosen shape and columns, and honor overrides.
    app.desktop_mode_ = false;
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.openSettings();
    app.openSettingsPage(settings_ui::Page::library_views);
    const auto setup = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& row) {
        return row.id == settings_ui::Id::default_grid_options && row.key == "console";
    });
    if (setup == app.settings_rows_.end()) return 10975;
    app.openSettingsPage(settings_ui::Page::default_grid, setup->key);
    if (app.settings_rows_.size() != 2 || app.settings_rows_[1].id != settings_ui::Id::default_grid_columns) return 10976;
    app.settings_state_.choice = 3; // Automatic, 3, 4, 5.
    app.settingsChoose(app.settings_rows_[1]);
    if (app.settings_.default_grids.at("console").columns != 5 || !capture(L"default-grid-console.png")) return 10977;
    app.library_console_ = L"PSP";
    if (app.libraryOptions().grid_columns != 5 || library_view::gridArt(app.libraryOptions()) != 0) return 10978;
    app.library_state_.options[app.libraryScope()].grid_columns = 8;
    if (app.libraryOptions().grid_columns != 8) return 10979;

    // An empty installation has a browseable Gacha source, without polluting All or Recent.
    app.library_console_.clear();
    app.settings_.enabled_pc_sources.insert("gacha");
    gacha::Locations empty_store; empty_store.catalog = true;
    auto scan = std::make_unique<PcLibraryMessage>();
    scan->generation = app.pc_token_->load();
    scan->library.visible = gacha::scan(empty_store);
    app.onPcLibrary(std::move(scan));
    app.buildShelves();
    app.openPcLibrary(GameSource::gacha);
    if (app.cards_.size() != std::size(gacha::titles) || std::any_of(app.public_library_.begin(), app.public_library_.end(),
        [](const Game& g) { return g.source == GameSource::gacha; })) return 10980;
    for (const auto& card : app.cards_) if (card.game.installed || !app.actionEnabled(card.game)) return 10981;
    const auto platforms = std::find_if(app.categories_.begin(), app.categories_.end(),
        [](const auto& category) { return category.id == "pc-platforms"; });
    if (platforms == app.categories_.end()) return 10982;
    app.showCategory(static_cast<size_t>(platforms - app.categories_.begin()));
    for (size_t i = 0; i < app.cards_.size(); ++i)
        if (app.cards_[i].game.source == GameSource::gacha) app.focusCard(i);
    app.scanning_ = app.startup_hold_ = false;
    app.snapCardsForTransition(); app.screen_transition_ = 1; app.arrived_ = 5;
    const auto& gacha_tile = app.cards_[app.selected_].game;
    if (gacha_tile.source != GameSource::gacha || app.backdropGames(gacha_tile).size() != std::size(gacha::titles)) return 10987;
    app.renderer_.setHero(app.selected_, pngFixture(138, 32, 18), HeroTone::dimmed, true);
    app.detail_ = 0; app.paint();
    app.detail_ = 1; app.paint();
    if (!capture(L"gacha-tv-icon.png")) return 10983;
    app.openCategoryMenu(); app.category_menu_progress_ = 1;
    if (!capture(L"mist-category-menu.png")) return 10984;
    app.closeCategoryMenu();
    app.desktop_mode_ = true; app.buildDesktopSidebar(); app.desktopShowSection("source:gacha");
    if (app.cards_.size() != std::size(gacha::titles) || app.desktopSearchScope() != L"Gacha") return 10985;
    for (int i = 0; i < 16; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
    if (!capture(L"gacha-desktop.png")) return 10986;
    return 0;
}
