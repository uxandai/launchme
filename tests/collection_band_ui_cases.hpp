// Included after LauncherUiTest: Siatka's "Kolekcje jako kafle" (src/app/library_collections.cpp). The
// option from Opcje widoku, the rows under the tiles, the pad between the top bar, the tiles and the
// games, a tile opening its collection and Back returning to it, the pointer. Covers are fixtures.

int LauncherUiTest::collectionBand(HWND window) {
    Launcher app;
    app.settings_.launch_animation = false;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 13000;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) return true;
        app.notifications_.clear();
        // The capture recreates the target. Give decoded art a frame to upload, then let the
        // grid's 350 ms cross-fade finish before sampling the wallpaper.
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] {
            app.paint(); Sleep(100); app.paint(); Sleep(380); app.paint();
        });
    };
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    const wchar_t* titles[] = {L"Alan Wake", L"Bastion", L"Celeste", L"Dead Cells", L"Elden Ring", L"Factorio", L"Gris", L"Hades",
                               L"Inside", L"Journey", L"Katana Zero", L"Limbo", L"Minecraft", L"Noita", L"Outer Wilds", L"Portal 2",
                               L"Quake", L"Rimworld", L"Stardew Valley", L"Tunic"};
    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    for (uint32_t i = 0; i < std::size(titles); ++i) {
        Game game{3000 + i, titles[i]};
        game.last_played = 100 + i;
        game.installed = true;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    // Four collections: more than fit beside each other on a narrow screen.
    app.collections_source_ = {{L"Co-op z Olą", {3000, 3001, 3002, 3003}, "band-coop"}, {L"Roguelike", {3001, 3003, 3007}, "band-rogue"},
                               {L"Na kanapę", {3004}, "band-sofa"}, {L"Kiedyś", {3010, 3011, 3012, 3013, 3014}, "band-later"}};
    app.buildShelves();
    app.openLibrary();
    for (size_t i = 0; i < app.public_library_.size(); ++i) {
        auto cover = std::make_unique<CoverMessage>();
        cover->key = gameKey(app.public_library_[i]); cover->generation = app.jobs_->generation.load();
        cover->bytes = pngFixture(static_cast<uint8_t>(30 + i * 9), 48, 48);
        app.onCover(std::move(cover));
    }
    if (app.libraryView() != library_view::View::grid) {
        app.library_controls_.options.view = library_view::View::grid; app.applyLibraryOptions();
    }
    if (app.libraryBandShown()) return 13001; // Off until chosen.
    // Opcje widoku → Kolekcje jako kafle (Siatka's third option).
    app.openLibraryPanel(library_ui::Panel::views);
    app.library_controls_.view_row = 3; app.adjustLibraryView(1);
    app.closeLibraryPanel(); app.library_controls_.focus = -1; app.focusCard(0);
    if (!app.library_controls_.options.grid_collections || !app.libraryBandShown() || app.libraryBandTiles().size() != 4) return 13002;
    settle();
    const auto view = app.renderer_.viewport();
    const auto options = app.libraryPresentation();
    const float head = library_layout::gridHead(library_view::View::grid, view.width, options);
    if (head < 200 || std::abs(app.cards_[0].y - (190 + head)) > 1) return 13003; // The rows start under the tiles.
    if (!capture(L"collection-band.png")) return 13004;
    // Up from the first row: the tiles; Right along them; Up to the top bar, Down back to the tiles.
    app.changeCategory(-1);
    if (!app.libraryBandFocused() || app.band_focus_ != 0) return 13005;
    settle();
    app.openContextMenu(); settle();
    if (!app.menu_open_ || app.tile_menu_.empty() || !app.tile_menu_.front().key.starts_with("collection:") ||
        !capture(L"collection-options.png")) return 13041;
    app.back();
    if (!app.libraryBandFocused()) return 13042;
    app.paint();
    if (!app.tile_backdrop_.starts_with("band:")) return 13052;
    const auto initial_backdrop = app.tile_backdrop_;
    for (size_t i = 0; i < app.cards_.size(); ++i) if (app.cards_[i].emphasis > 0.05f) return 13006; // No card looks focused.
    app.navigate(1); app.navigate(1); app.navigate(1); app.navigate(1);
    if (app.band_focus_ != 3) return 13007;
    settle();
    // The tiles stand in the grid's columns: the row slides only when there are more of them.
    if ((app.band_slide_ > 0) != (app.libraryBandTiles().size() > static_cast<size_t>(app.libraryColumns()))) return 13008;
    app.paint();
    if (!app.tile_backdrop_.starts_with("band:") || app.tile_backdrop_ == initial_backdrop) return 13053;
    if (!capture(L"collection-band-focus.png")) return 13009;
    if (app.libraryTabsShown()) return 13022; // The tiles lead to the collections: no tabs above them.
    { // Left on the first tile opens Opcje widoku, as from the grid's first column; Back returns to the tile.
        const int last = app.band_focus_;
        app.libraryBandFocus(0); app.libraryHorizontal(-1, true);
        if (app.library_controls_.panel != library_ui::Panel::views) return 13026;
        app.back();
        if (app.library_controls_.open() || !app.libraryBandFocused() || app.band_focus_ != 0) return 13027;
        app.libraryBandFocus(last);
    }
    app.changeCategory(-1);
    if (app.libraryBandFocused() || app.library_controls_.focus != library_ui::filters_button) return 13010;
    app.changeCategory(1);
    if (!app.libraryBandFocused() || app.band_focus_ != 3) return 13011;
    // A tile opens its collection; Back returns to it.
    app.navigate(-1); app.navigate(-1);
    if (app.band_focus_ != 1) return 13012;
    app.accept();
    if (app.library_category_ != "band-rogue") return 13013;
    if (app.cards_.size() != 3) return 13020;
    if (app.libraryBandShown() || !app.libraryTabsShown()) return 13021;
    app.back();
    if (app.screen_ != ScreenMode::library || !app.library_category_.empty() || !app.libraryBandFocused() || app.band_focus_ != 1) return 13014;
    // Down: the games again.
    app.changeCategory(1);
    if (app.libraryBandFocused() || app.selected_ >= static_cast<size_t>(app.libraryColumns())) return 13015;
    // The pointer: a tile under it lights up and a click opens it.
    settle();
    const auto tile = collection_band::tile(0, view.width, app.grid_scroll_, app.band_slide_, options);
    const float x = (tile.left + tile.right) * 0.5f, y = (tile.top + tile.bottom) * 0.5f;
    if (app.libraryBandHit(x, y) != 0) return 13016;
    app.click(x * view.scale, y * view.scale, false);
    if (app.library_category_ != "band-coop") return 13017;
    app.back();
    if (!app.library_category_.empty()) return 13018;
    // Plakaty: the tiles' covers take the grid's shape; Kształt kafelków (square) their corners.
    app.library_controls_.options.grid_art = library_view::GridArt::posters; app.applyLibraryOptions();
    app.renderer_.setTileShape(AppSettings::TileShape::square); app.focusCard(0); app.changeCategory(-1); settle();
    {
        const auto posters = app.libraryPresentation();
        if (!app.libraryBandFocused() || collection_band::tileHeight(view.width, posters) < collection_band::tileWidth(view.width, posters) * 1.4f) return 13023;
        ViewContext context; app.focusContext(context);
        if (!context.band_glide) return 13024; // The ring springs.
    }
    if (!capture(L"collection-band-posters.png")) return 13025;
    app.library_controls_.options.grid_art = library_view::GridArt::squares; app.applyLibraryOptions();
    app.renderer_.setTileShape(AppSettings::TileShape::squircle); app.focusCard(0); settle();
    { // Scrolling: the collection tiles ride with the game tiles, gliding at their rate instead of jumping.
        const float maximum = library_layout::maxScroll(app.libraryView(), app.cards_.size(), view.width, view.height, app.libraryPresentation());
        if (maximum < 60) return 13028;
        const float before = app.band_scroll_, target = std::min(maximum, 320.0f);
        app.grid_scroll_ = target;
        app.last_frame_ -= std::chrono::milliseconds(16); app.tick();
        if (!(app.band_scroll_ > before + 1 && app.band_scroll_ < target - 1)) return 13029; // Mid-glide, not there at once.
        const float rows = 190 + library_layout::gridHead(library_view::View::grid, view.width, app.libraryPresentation());
        if (std::abs(app.cards_[0].y - (rows - app.band_scroll_)) > 2) return 13030; // The tiles and the games move together.
        settle();
        if (app.band_scroll_ != app.grid_scroll_ || std::abs(app.cards_[0].y - (rows - target)) > 1) return 13031;
        // Up to the tiles: the page glides back to the top; Down returns to the first row, not where the wheel left the focus.
        app.selected_ = std::min<size_t>(app.cards_.size() - 1, static_cast<size_t>(app.libraryColumns()) * 2 + 1);
        app.libraryBandFocus(0);
        app.last_frame_ -= std::chrono::milliseconds(16); app.tick();
        if (app.grid_scroll_ != 0 || app.band_scroll_ <= 1) return 13032;
        settle();
        app.changeCategory(1);
        if (app.libraryBandFocused() || app.selected_ != 1) return 13033;
        app.focusCard(0); settle();
    }
    // A tile has its own artwork identity. A local pick must keep the requested kind on both screens.
    app.libraryBandFocus(0);
    const auto key = app.focusedTileKey(), scope = app.tileScope(key);
    const auto pick = [&](ArtworkKind kind, uint32_t id) {
        const auto game = app.tileArtworkGame(key);
        app.openArtworkBrowser(game, kind, key);
        if (!app.artworkOpen() || app.artwork_state_.kind() != kind || app.artwork_state_.railCount() != 1) return false;
        app.pick_image_ = [](HWND) { return std::filesystem::path(L"tile.png"); };
        app.openLocalArtwork();
        {
            std::lock_guard lock(app.artwork_jobs_->mutex);
            if (app.artwork_jobs_->jobs.empty() || app.artwork_jobs_->jobs.front().kind != kind ||
                app.artwork_jobs_->jobs.front().type != ArtworkBrowserMessage::Type::local) return false;
        }
        auto applied = std::make_unique<ArtworkBrowserMessage>();
        applied->type = ArtworkBrowserMessage::Type::local; applied->generation = app.artwork_jobs_->generation.load();
        applied->kind = kind; applied->asset_id = id; applied->bytes = pngFixture(196, 160, 80, true, WICRect{10, 10, 120, 42});
        if (!cacheArtworkVariant(game, kind, id, applied->bytes, coverCacheDirectory())) return false;
        app.onArtworkBrowser(std::move(applied));
        if (app.artwork_state_.applying || !app.artwork_state_.custom[0] || selectedArtworkId(game, kind, coverCacheDirectory()) != id) return false;
        app.closeArtworkBrowser();
        return app.focusedTileKey() == key;
    };
    if (!pick(ArtworkKind::logo, 0x80000031u) || !app.settings_.tile_logos.contains(scope)) return 13043;
    if (!pick(ArtworkKind::hero, 0x80000032u) || !app.settings_.tile_backgrounds.contains(scope)) return 13044;
    // Loading the selected backdrop reads the saved variant on a worker and posts it back to this window.
    app.paint();
    bool delivered = false;
    for (const auto end = GetTickCount64() + 3000; !delivered && GetTickCount64() < end; Sleep(5)) {
        MSG m{};
        while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE)) {
            app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
            delivered = true;
        }
    }
    if (!delivered || app.tile_backdrop_ != scope) return 13051;
    settle(); app.detail_ = 0; app.paint(); app.detail_ = 1; app.paint();
    if (!capture(L"collection-custom-logo.png")) return 13045;
    app.setTileArtwork(key, true, {}); app.setTileArtwork(key, false, {});
    if (app.settings_.tile_logos.contains(scope) || app.settings_.tile_backgrounds.contains(scope)) return 13046;
    app.openTileSettings(key, settings_ui::Page::tile_places);
    if (!app.settings_state_.at(settings_ui::Page::tile_places) || app.settings_rows_.size() < 5) return 13047;
    app.tileSettingsActivate(app.settings_rows_.back());
    if (!app.settings_.hidden_sidebar.contains(scope) || !app.settings_.hidden_band.contains(scope) ||
        app.homeRowOnHome("band-coop") || app.homeRowTab("band-coop") || app.notifications_.empty()) return 13048;
    app.tileSettingsActivate(app.settings_rows_.back());
    if (app.settings_.hidden_sidebar.contains(scope) || app.settings_.hidden_band.contains(scope) || !app.homeRowOnHome("band-coop")) return 13049;
    const auto settings = settings_ui::Layout::of(view.width, view.height, app.settings_state_, app.settings_rows_);
    const auto back = settings.pageBack();
    app.settingsClick(back.left + 10, back.top + 10);
    if (!app.libraryBandFocused()) return 13050;
    app.focusCard(0);
    // Off again: the rows return to the top.
    app.openLibraryPanel(library_ui::Panel::views);
    app.library_controls_.view_row = 3; app.adjustLibraryView(-1);
    app.closeLibraryPanel(); app.library_controls_.focus = -1; app.focusCard(0); settle();
    if (app.libraryBandShown() || std::abs(app.cards_[0].y - 190) > 1) return 13019;
    return 0;
}
