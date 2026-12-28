// Included after LauncherUiTest: Built-in Soundtrack Player UI regression & visual capture test
// (TV tile + bottom bar mini-widget popup, full TV player + visualizer, Desktop Soundtracks page
// above Friends + Spotify-style bottom bar, Dashboard Media widget with cover art, settings & audio floor).
int LauncherUiTest::musicPlayer(HWND window) {
    Launcher app; app.settings_.home_top = AppSettings::HomeTop::categories; app.settings_.quick_bar_fold = false; app.settings_.panel_combined = false;
    app.hwnd_ = window;
    app.boundary_feedback_ = [] {};
    app.execute_ = [](HWND, const GameAction&) -> INT_PTR { return 42; };
    if (!app.renderer_.initialize(window)) return 8900;

    // 1. Seed a rich library of 4 games with synthetic cover art.
    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    Game g1{367520, L"Hollow Knight"}; g1.installed = true; g1.last_played = 9000;
    Game g2{1245620, L"Elden Ring"}; g2.installed = true; g2.last_played = 8000;
    Game g3{1145360, L"Hades"}; g3.installed = true; g3.last_played = 7000;
    Game g4{292030, L"The Witcher 3: Wild Hunt"}; g4.installed = true; g4.last_played = 6000;
    library->games = {g1, g2, g3, g4};
    app.onLibrary(std::move(library));

    const auto makeCover = [](uint8_t r0, uint8_t g0, uint8_t b0) -> ImageBytes {
        image_codec::Image img;
        img.width = 256; img.height = 256;
        img.pixels.resize(256u * 256u * 4u);
        for (uint32_t y = 0; y < 256; ++y) {
            for (uint32_t x = 0; x < 256; ++x) {
                const size_t i = (static_cast<size_t>(y) * 256u + x) * 4u;
                img.pixels[i + 0] = static_cast<uint8_t>(std::min(255u, b0 + y / 3u));
                img.pixels[i + 1] = static_cast<uint8_t>(std::min(255u, g0 + (x + y) / 5u));
                img.pixels[i + 2] = static_cast<uint8_t>(std::min(255u, r0 + x / 3u));
                img.pixels[i + 3] = 255;
            }
        }
        return std::make_shared<std::vector<uint8_t>>(image_codec::encodePng(img));
    };
    app.art_.at(gameKey(g1)).cover = makeCover(42, 92, 165);
    app.art_.at(gameKey(g1)).hero = makeCover(26, 62, 118);
    app.art_.at(gameKey(g2)).cover = makeCover(168, 128, 42);
    app.art_.at(gameKey(g2)).hero = makeCover(126, 92, 32);
    app.art_.at(gameKey(g3)).cover = makeCover(175, 42, 62);
    app.art_.at(gameKey(g4)).cover = makeCover(52, 130, 95);

    const auto capturePng = [&](const wchar_t* name) -> bool {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        std::filesystem::create_directories(folder);
        app.screen_transition_ = 1.0f;
        app.paint();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };

    // 2. Verify defaults: TV tile OFF, bottom bar ON, desktop sidebar ON, mute_on_game ON, resume toggles OFF.
    if (app.settings_.music_tile || !app.settings_.music_bar || !app.settings_.desktop_sidebar_music ||
        !app.settings_.music_mute_on_game || app.settings_.music_resume_tv || app.settings_.music_resume_desktop)
        return 8901;

    // 3. Verify TV home tile exists and opens Soundtrack Player; ThemeStudio toggles hide/show it.
    const auto findMusicTile = [&]() -> int {
        for (size_t i = 0; i < app.cards_.size(); ++i)
            if (app.cards_[i].game.kind == GameKind::music) return static_cast<int>(i);
        return -1;
    };
    if (findMusicTile() >= 0) return 27009;
    app.settings_.music_tile = true; app.buildShelves(); app.showCategory(0);
    const int music_tile_idx = findMusicTile();
    if (music_tile_idx < 0) return 8902;
    app.selected_ = static_cast<size_t>(music_tile_idx);
    if (app.category_ < app.categories_.size()) app.categories_[app.category_].selected = app.selected_;
    app.rebuildCards(true);
    app.paint();
    if (!capturePng(L"music-tv-home-tile.png")) return 8922;

    app.openSettings();
    app.themeStudio(true);
    app.theme_.advanced[static_cast<int>(theme_ui::Tab::bar)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::bar));
    int bar_opt = -1;
    for (int i = 0; i < static_cast<int>(app.theme_.options.size()); ++i)
        if (app.theme_.options[static_cast<size_t>(i)].id == settings_ui::Id::music_bar) bar_opt = i;
    if (bar_opt < 0 || !app.theme_.options[static_cast<size_t>(bar_opt)].on) return 8903;
    app.theme_.advanced[static_cast<int>(theme_ui::Tab::layout)] = true;
    app.themeSetTab(static_cast<int>(theme_ui::Tab::layout));
    int tile_opt = -1;
    for (int i = 0; i < static_cast<int>(app.theme_.options.size()); ++i)
        if (app.theme_.options[static_cast<size_t>(i)].id == settings_ui::Id::music_tile) tile_opt = i;
    if (tile_opt < 0 || !app.theme_.options[static_cast<size_t>(tile_opt)].on) return 8904;
    app.themeToggle(tile_opt);
    if (app.settings_.music_tile || findMusicTile() >= 0) return 8905;
    app.themeToggle(tile_opt);
    if (!app.settings_.music_tile || findMusicTile() < 0) return 8906;
    app.themeStudio(false);
    while (app.settingsOpen()) app.back();

    // 4. Populate an installed Steam OST + an owned uninstalled ("Do instalacji") Steam OST + live visualizer.
    soundtrack_catalog::Album ost;
    ost.id = "steam:598190";
    ost.title = L"Hollow Knight — Official Soundtrack";
    ost.subtitle = L"Steam OST · FLAC";
    ost.game_key = gameKey(g1);
    ost.steam_appid = 598190;
    ost.parent_steam_appid = g1.app_id;
    ost.steam_installed = true;
    ost.steam_owned = true;
    ost.source = "steam";
    ost.tracks = {
        {"local:0", L"Enter Hallownest", L"Christopher Larkin", 89.0, 0, 0, "", L"01.flac"},
        {"local:1", L"Dirtmouth", L"Christopher Larkin", 115.0, 0, 0, "", L"02.flac"},
        {"local:2", L"Crossroads", L"Christopher Larkin", 147.0, 0, 0, "", L"03.flac"},
        {"local:3", L"Greenpath", L"Christopher Larkin", 217.0, 0, 0, "", L"04.flac"},
        {"local:4", L"City of Tears", L"Christopher Larkin", 178.0, 0, 0, "", L"05.flac"},
    };
    soundtrack_catalog::Album ost_uninstalled;
    ost_uninstalled.id = "steam:1456020";
    ost_uninstalled.title = L"Hades: Original Soundtrack";
    ost_uninstalled.subtitle = L"Steam OST";
    ost_uninstalled.game_key = gameKey(g3);
    ost_uninstalled.steam_appid = 1456020;
    ost_uninstalled.parent_steam_appid = g3.app_id;
    ost_uninstalled.steam_installed = false;
    ost_uninstalled.steam_owned = true;
    ost_uninstalled.source = "steam";
    app.music_.steam_albums = {ost, ost_uninstalled};
    app.music_.steam_scanned = true;
    app.musicPlayAlbum(ost, 1, false, 42.0);
    if (!app.music_.active || app.music_.playing_index != 1) return 8907;
    for (size_t i = 0; i < app.music_.spectrum.size(); ++i)
        app.music_.spectrum[i] = 0.25f + 0.65f * std::abs(std::sin(static_cast<float>(i) * 0.45f + 0.7f));

    // 5. Open full TV Soundtrack Player: capture All filter, Steam OST filter (installed + Do instalacji), and album view.
    app.openMusicPlayer();
    if (!app.musicPlayerOpen()) return 8908;
    app.paint();
    if (!capturePng(L"music-tv-catalog.png")) return 8909;

    // Verify top search bar navigation never switches filters accidentally.
    app.music_.focus = music_ui::FocusZone::search;
    app.musicPad(1, 0, false, false, false, false, false, false);
    if (app.music_.filter != music_ui::Filter::all || app.music_.focus != music_ui::FocusZone::search) return 8927;
    app.musicPad(-1, 0, false, false, false, false, false, false);
    if (app.music_.filter != music_ui::Filter::all || app.music_.focus != music_ui::FocusZone::back) return 8928;
    app.music_.focus = music_ui::FocusZone::list;

    app.music_.filter = music_ui::Filter::steam_ost;
    app.musicBuildCatalog();
    if (app.music_.catalog_entries.size() != 2 || app.music_.catalog_entries[1].steam_installed) return 8925;
    app.paint();
    if (!capturePng(L"music-tv-steam-ost.png")) return 8926;
    app.music_.filter = music_ui::Filter::all;
    app.musicBuildCatalog();

    app.music_.opened_album = ost;
    app.music_.in_album = true;
    app.music_.track_selected = 1;
    app.music_.focus = music_ui::FocusZone::tracks;
    app.paint();
    if (!capturePng(L"music-tv-album.png")) return 8910;

    // 6. Close player, open TV bottom quick bar -> select Muzyka -> verify compact mini-player popup!
    app.closeMusicPlayer();
    if (app.musicPlayerOpen()) return 8911;
    app.openQuick();
    app.quick_progress_ = 1.0f;
    const int bar_count = quick_menu::count(quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask());
    int music_bar_idx = -1;
    for (int i = 0; i < bar_count; ++i)
        if (quick_menu::action(i, quick_menu::store_slots, false, app.settings_.screenshots_bar, app.quickBarMask()) == quick_menu::Action::music)
            music_bar_idx = i;
    if (music_bar_idx < 0) return 8912;
    // The dot of a playing soundtrack, on an icon at rest and on the focused one.
    app.soundtrack_playing_ = [] { return true; };
    app.quick_selected_ = 0; app.paint();
    if (!capturePng(L"music-bar-dot.png")) return 8915;
    app.quick_selected_ = music_bar_idx; app.paint();
    if (!capturePng(L"music-bar-dot-focused.png")) return 8915;
    app.soundtrack_playing_ = [&app] { return app.audio_.soundtrackPlaying(); };
    app.quickAccept();
    if (!app.musicPopupOpen()) return 8913;
    app.paint();
    if (!capturePng(L"music-tv-popup.png")) return 8914;
    app.closeMusicPopup();
    app.closeQuick();
    app.quick_progress_ = 0.0f;

    // 7. Dashboard Media widget shows our Soundtrack Player with cover art!
    app.toggleFriendsDrawer();
    app.friends_progress_ = 1.0f;
    app.paint();
    if (!capturePng(L"music-media-widget.png")) return 8915;
    app.closeFriends();
    app.friends_progress_ = 0.0f;

    // 8. Desktop mode: "Soundtracki" appears ABOVE "Zrzuty ekranu" in sidebar, opens docked player, Spotify bottom bar shown!
    app.setDesktopMode(true);
    app.buildDesktopSidebar();
    const int music_idx = app.desktopEntryIndex("music");
    const int shots_idx = app.desktopEntryIndex("screenshots");
    const int friends_idx = app.desktopEntryIndex("friends");
    if (music_idx < 0 || shots_idx < 0 || friends_idx < 0 || music_idx <= friends_idx || music_idx >= shots_idx) return 8916;
    if (!app.musicDesktopBarShown()) return 8917;
    app.paint();
    // Nothing of the window lies under the bar: the sidebar's card, the library and a docked page end above it.
    if (app.desktopLayout().companionCard().bottom > app.musicDesktopBarLayout().bounds.top || app.desktopLayout().main().bottom > app.musicDesktopBarLayout().bounds.top ||
        app.desktopDock().bottom > app.musicDesktopBarLayout().bounds.top) return 8917;
    if (!capturePng(L"music-desktop-library-bar.png")) return 8918;

    // The bar's cover, over the sidebar's bottom rows, opens the player and must not leak to the sidebar.
    {
        const float scale = app.renderer_.desktopViewport().scale;
        const auto cov = app.musicDesktopBarLayout().coverArea();
        app.click((cov.left + cov.right) * 0.5f * scale, (cov.top + cov.bottom) * 0.5f * scale, false);
        if (!app.musicPlayerOpen() || !app.desktopSheet()) return 8930;
        app.back();
    }
    app.desktopPickEntry(app.desktop_entries_[static_cast<size_t>(music_idx)], false);
    if (!app.musicPlayerOpen() || !app.desktopSheet()) return 8919;
    if (app.musicDesktopBarShown() || app.desktopDock().bottom < app.renderer_.desktopViewport().height - 1) return 8930; // One player here: the page's own.
    app.paint();
    if (!capturePng(L"music-desktop-player.png")) return 8920;
    app.music_.in_album = false;
    app.musicBuildCatalog();
    app.paint();
    if (!capturePng(L"music-desktop-catalog.png")) return 8929;

    {
        const auto bar_view = app.renderer_.desktopViewport();
        // Ambient game hero backdrop is wired into View::backdrop_slot for linked games.
        music_ui::View bv;
        app.musicFillView(bv, true);
        if (bv.backdrop_slot < 0) return 8931;

        const auto dock = app.desktopDock();
        const auto sheet = desktop_ui::artworkSheet(bar_view.width, bar_view.height, dock.left);
        const auto sp = sheet.panel();
        const auto sh = sheet.header();
        const float bot = sp.bottom;
        const music_ui::ScreenLayout ml{{sp.left, sh.bottom, sp.right, bot}, true};

        // Clicking Now Playing cover while browsing the catalog jumps straight into the playing album's tracklist!
        const auto nc = ml.nowCover();
        app.click((nc.left + nc.right) * 0.5f * bar_view.scale, (nc.top + nc.bottom) * 0.5f * bar_view.scale, false);
        if (!app.music_.in_album || app.music_.opened_album.id != ost.id) return 8932;

        // Clicking the Game icon in the album header opens the linked game's Details page (and Back returns to Music!).
        const auto gb = ml.albumGameBtn(false);
        app.click((gb.left + gb.right) * 0.5f * bar_view.scale, (gb.top + gb.bottom) * 0.5f * bar_view.scale, false);
        if (app.screen_ != ScreenMode::details) return 8933;
        app.back();
        if (!app.musicPlayerOpen()) return 8934;

        // Switching YouTube source ("Źródło") on a game album must preserve its cover, game link, and album ID!
        soundtrack_catalog::Album yt_game_album;
        yt_game_album.id = "game:" + gameKey(g1);
        yt_game_album.title = g1.name;
        yt_game_album.subtitle = L"Old Channel";
        yt_game_album.game_key = gameKey(g1);
        yt_game_album.source = "youtube_playlist";
        yt_game_album.youtube_url = "https://www.youtube.com/playlist?list=PLold0000000001";
        const int original_slot = app.musicCoverSlotFor(yt_game_album.id, {}, yt_game_album.game_key);
        app.music_.opened_album = yt_game_album;
        app.music_.in_album = true;
        app.music_.game_yt_alternatives.clear();
        app.music_player_run_ = [](const std::filesystem::path&, const std::filesystem::path&,
                                   const std::vector<std::wstring>&, const std::function<bool()>&) {
            return helper_process::Result{};
        };
        app.musicSwitchGameAlternative();
        if (!app.music_.source_switch_target || app.music_.source_switch_target->album_id != yt_game_album.id) return 8935;
        soundtrack_catalog::SearchItem picked;
        picked.id = "PLnew0000000002";
        picked.title = L"Hollow Knight Complete OST";
        picked.channel = L"Christopher Larkin";
        picked.is_playlist = true;
        picked.url = "https://www.youtube.com/playlist?list=PLnew0000000002";
        app.music_.yt_results = {picked};
        app.music_.showing_yt_results = true;
        app.musicBuildCatalog();
        app.musicOpenCatalogIndex(0);
        music_ui::View sv;
        app.musicFillView(sv, true);
        if (!sv.in_album || original_slot < 0 || sv.album_cover_slot != original_slot || !sv.album_has_game ||
            app.music_.opened_album.id != yt_game_album.id || app.music_.opened_album.youtube_url != picked.url)
            return 8936;
        app.music_player_run_ = {};

        // While yt-dlp is downloading, Now Playing & View report ytdlp_downloading (instead of "Buforowanie…"),
        // and musicOnYtDlpReady("") auto-retries the pending playback and clears pending state.
        app.ytdlp_busy_ = true;
        app.music_.buffering = true;
        app.music_.pending_ytdlp_kind = MusicPlayerState::PendingYtDlp::play_track;
        app.music_.pending_ytdlp_track_index = 1;
        music_ui::View yv;
        app.musicFillView(yv, true);
        if (!yv.ytdlp_downloading || !yv.now.ytdlp_downloading) return 8937;
        app.ytdlp_busy_ = false;
        app.musicOnYtDlpReady(L"");
        if (app.music_.pending_ytdlp_kind != MusicPlayerState::PendingYtDlp::none ||
            app.music_.playing_index != 1 || app.music_.buffering)
            return 8938;

        // Switching from album A (track 0 playing) to album B (track 0 clicked) must start a new stream
        // instead of falsely matching album B's track 0 against itself on the chapter-seek fast path!
        soundtrack_catalog::Album yt_a;
        yt_a.id = "game:hades"; yt_a.title = L"Hades"; yt_a.source = "youtube_playlist";
        yt_a.tracks = {{"h0", L"No Escape", L"Darren Korb", 140.0, 0.0, 0.0, "HADES_VID_0", {}}};
        soundtrack_catalog::Album yt_b;
        yt_b.id = "game:nfs2"; yt_b.title = L"Need for Speed II SE"; yt_b.source = "youtube_playlist";
        yt_b.tracks = {{"n0", L"Romulus 3", L"Rom Di Prisco", 210.0, 0.0, 0.0, "NFS2_VID_00", {}}};
        app.musicPlayAlbum(yt_a, 0, false);
        app.music_.active_stream_yt_id = "HADES_VID_0";
        const uint64_t gen_before = app.music_.stream_generation->load();
        app.musicPlayAlbum(yt_b, 0, false);
        if (app.music_.stream_generation->load() <= gen_before ||
            app.music_.active_stream_yt_id == "HADES_VID_0" ||
            app.music_.playing_album.id != yt_b.id)
            return 8939;

        // Explicit Play while a game is running overrides music_mute_on_game for that session,
        // and background_mode_ suppresses all UI repaint requests so gaming never glitches.
        app.settings_.music_mute_on_game = true;
        app.pending_launch_ = true;
        bool np = false, dec = false;
        app.tickMusicPlayer(0.016f, np, dec);
        if (!app.audio_.soundtrackSystemPaused()) return 8940;
        app.musicPlayAlbum(yt_b, 0, false);
        app.tickMusicPlayer(0.016f, np, dec);
        if (app.audio_.soundtrackSystemPaused() || !app.music_.manual_override_game_mute) return 8941;
        app.background_mode_ = true;
        app.music_.buffering = true;
        np = false; dec = false;
        app.tickMusicPlayer(0.016f, np, dec);
        if (np || dec) return 8942;
        app.background_mode_ = false;
        app.music_.buffering = false;
        app.pending_launch_ = false;

        // Gamepad/keyboard focus on the seek bar (Up from controls -> FocusZone::seek, Left/Right +/- 10 s).
        app.music_.focus = music_ui::FocusZone::controls;
        app.music_.last_known_pos = 30.0;
        app.music_.track_duration = 180.0;
        app.musicPad(0, -1, false, false, false, false, false, false);
        if (app.music_.focus != music_ui::FocusZone::seek) return 8943;
        app.musicPad(1, 0, false, false, false, false, false, false);
        if (std::abs(app.music_.last_known_pos - 40.0) > 0.5) return 8944;
        app.musicPad(-1, 0, false, false, false, false, false, false);
        if (std::abs(app.music_.last_known_pos - 30.0) > 0.5) return 8945;
        app.musicPad(0, 1, false, false, false, false, false, false);
        if (app.music_.focus != music_ui::FocusZone::controls) return 8946;
    }

    // A long library must not become a per-frame copy or an unbounded list of artwork reads.
    app.music_.in_album = app.music_.showing_yt_results = app.music_.searching_yt = false;
    app.music_.catalog_entries.clear();
    for (int i = 0; i < 3000; ++i) {
        MusicPlayerState::CatalogEntry entry;
        entry.id = "test:" + std::to_string(i);
        entry.game_key = gameKey(g1);
        app.music_.catalog_entries.push_back(std::move(entry));
    }
    app.music_.catalog_scroll = 0;
    music_ui::View grid;
    app.musicFillView(grid, true);
    if (grid.catalog_count != 3000 || grid.catalog.empty() || grid.catalog.size() >= 64 ||
        app.music_.cover_slots.contains("test:2999")) return 8947;
    const auto layout = app.musicScreenLayout();
    for (int row = 10; row <= 200; row += 10) {
        app.music_.catalog_scroll = row * (layout.catalogCardH() + layout.catalogCellGap());
        app.musicFillView(grid, true);
        if (!grid.catalog_first || grid.catalog.empty() ||
            grid.catalog.front().id != "test:" + std::to_string(grid.catalog_first) ||
            app.music_.cover_slots.size() > MusicPlayerState::cover_limit + MusicPlayerState::backdrop_limit ||
            app.music_.image_reads > MusicPlayerState::read_limit) return 8948;
    }
    if (app.music_.cover_slots.contains("test:0") || !app.music_.cover_slots.contains(app.music_.playing_album.id)) return 8949;
    const auto clock_before = app.music_.image_clock;
    music_ui::DesktopBarView bar;
    music_ui::PopupView popup;
    app.music_.popup_open = true;
    const auto page = std::exchange(app.screen_, ScreenMode::shelves); // The bar stands under every page but the player's own.
    app.musicFillDesktopBar(bar);
    app.screen_ = page;
    app.musicFillPopup(popup);
    app.music_.popup_open = false;
    if (!bar.shown || !popup.open || bar.now.title.empty() || bar.now.title != popup.now.title ||
        app.music_.image_clock != clock_before) return 8950;

    // 9. Pause keeps active session (holds audio floor & keeps the bar undismissed); Stop clears active playback and hides bar.
    app.musicTogglePlayPause();
    if (!app.music_.active || !app.audio_.soundtrackUserPaused() || app.music_.bar_dismissed) return 8923;
    app.musicTogglePlayPause();
    if (!app.music_.active || app.audio_.soundtrackUserPaused()) return 8924;
    app.musicStop();
    if (app.music_.active || app.musicDesktopBarShown()) return 8921;

    app.music_.in_album = true;
    app.music_.opened_album = ost_uninstalled;
    app.music_.focus = music_ui::FocusZone::album_actions;
    app.execute_ = [](HWND, const GameAction&) -> INT_PTR { return 32; };
    app.musicSwitchGameAlternative();
    if (!app.music_.pending_installs.empty() || app.notification_center_.items.empty() ||
        app.notification_center_.items.front().kind != NotificationKind::error) return 8951;
    app.execute_ = [](HWND, const GameAction&) -> INT_PTR { return 33; };
    app.musicSwitchGameAlternative();
    app.musicInstallFinished(ost_uninstalled);
    if (!app.music_.pending_installs.contains(ost_uninstalled.steam_appid) || app.music_.opened_album.steam_installed ||
        app.notifications_.empty() || app.notifications_.back().kind != NotificationKind::download) return 8952;
    auto installed = ost_uninstalled;
    installed.steam_installed = true;
    installed.tracks = ost.tracks;
    app.musicInstallFinished(installed);
    if (!app.music_.pending_installs.empty() || !app.music_.opened_album.steam_installed ||
        !app.music_.steam_albums[1].steam_installed || app.music_.focus != music_ui::FocusZone::tracks) return 8953;

    // Hold the first snapshot while two newer saves arrive. Only the latest must follow it.
    MusicPlayerState::SessionWrites writes;
    soundtrack_catalog::SessionState snapshot;
    if (!writes.enqueue(snapshot) || !writes.take()) return 8954;
    snapshot.track_index = 1;
    if (writes.enqueue(snapshot)) return 8955;
    snapshot.track_index = 2;
    snapshot.favorites = {"last"};
    if (writes.enqueue(snapshot)) return 8956;
    const auto last = writes.take();
    if (!last || last->track_index != 2 || last->favorites != snapshot.favorites || writes.take() ||
        !writes.enqueue(snapshot)) return 8957;

    return 0;
}
