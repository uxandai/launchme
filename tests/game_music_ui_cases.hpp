// Included after LauncherUiTest: Game music settings toggle, mutual exclusion with game videos
// and store trailers, unconditional Launchme menu music suppression, audio row notice and persistence.
int LauncherUiTest::gameMusic(HWND window) {
    Launcher app;
    app.hwnd_ = window;
    app.boundary_feedback_ = [] {};
    app.game_music_resolve_ = [](const game_music::ResolveOptions&) { return game_music::ResolveResult{}; };
    if (!app.renderer_.initialize(window)) return 9101;

    app.settings_ = AppSettings{};
    app.settings_.game_videos = true;
    app.settings_.steam_trailers = true;
    app.settings_.game_music = false;
    app.audio_.suppressMusic(false);

    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::audio));
    app.buildSettingsRows();

    using settings_ui::Id;
    const auto rowOf = [&](Id id) -> int {
        for (size_t i = 0; i < app.settings_rows_.size(); ++i)
            if (app.settings_rows_[i].id == id) return static_cast<int>(i);
        return -1;
    };
    const auto activate = [&](Id id) -> bool {
        const int idx = rowOf(id);
        if (idx < 0) return false;
        app.settings_state_.options = true;
        app.settings_state_.selected[app.settings_state_.category] = idx;
        app.settingsActivate();
        return true;
    };

    const int music_idx = rowOf(Id::game_music); // With the other sounds, no longer under the trailers in Media.
    if (music_idx < 0 || rowOf(Id::steam_trailers) >= 0) return 9102;
    if (app.settings_rows_[static_cast<size_t>(music_idx)].description.find(L"Launchme") == std::wstring::npos) return 9103;
    if (rowOf(Id::game_music_volume) >= 0) return 9104;

    // Enabling game_music suppresses Launchme music while allowing muted videos and trailers to stay enabled.
    if (!activate(Id::game_music)) return 9105;
    if (!app.settings_.game_music || !app.settings_.game_videos || !app.settings_.steam_trailers) return 9106;
    if (!app.audio_.musicSuppressed()) return 9107;
    app.openSettingsPage(settings_ui::Page::game_music); // Its options: a page of their own, there while it is on.
    if (rowOf(Id::game_music_volume) < 0 || rowOf(Id::game_music_space) < 0 || rowOf(Id::game_music_ytdlp) < 0) return 9108;

    // Audio category shows muted notice on Launchme's background music slider.
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::audio));
    app.buildSettingsRows();
    const int bg_music_idx = rowOf(Id::music);
    if (bg_music_idx < 0) return 9109;
    if (app.settings_rows_[static_cast<size_t>(bg_music_idx)].description.find(L"Wyciszona") == std::wstring::npos) return 9110;

    // Toggling steam_trailers and game_videos keeps game_music enabled; only disabling game_music unsuppresses Launchme music.
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::media));
    app.buildSettingsRows();
    if (!activate(Id::steam_trailers)) return 9111;
    if (app.settings_.steam_trailers || !app.settings_.game_music) return 9112;
    if (!app.audio_.musicSuppressed()) return 9113;

    if (!activate(Id::game_videos)) return 9114;
    if (app.settings_.game_videos || !app.settings_.game_music || !app.audio_.musicSuppressed()) return 9115;
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::audio));
    app.buildSettingsRows();
    if (!activate(Id::game_music)) return 9116;
    if (app.settings_.game_music || app.audio_.musicSuppressed()) return 9117;

    // Persistence round-trip preserves game_music alongside game_videos and steam_trailers.
    const auto parsed = parseAppSettings("game_videos=1\nsteam_trailers=1\ngame_music=1\ngame_music_volume=0.75\ngame_music_space_mb=1000\n");
    if (!parsed.game_music || !parsed.game_videos || !parsed.steam_trailers) return 9118;
    if (std::abs(parsed.game_music_volume - 0.75f) > 0.001f || parsed.game_music_space_mb != 1000) return 9119;
    if (parseAppSettings("game_music_space_mb=777\n").game_music_space_mb != 500) return 9121;

    // Game music plays in TV mode only (never desktop mode), and losing focus pauses without resetting game_music_key_.
    app.settings_.game_music = true;
    app.runtime_started_ = true;
    app.screen_ = ScreenMode::shelves;
    app.cards_.clear();
    {
        Game g;
        g.kind = GameKind::steam;
        g.source = GameSource::steam;
        g.app_id = 367520;
        g.name = L"Hollow Knight";
        g.installed = true;
        app.cards_.push_back({g});
    }
    app.desktop_mode_ = false;
    if (!app.gameMusicCandidate()) return 9124;
    app.game_music_key_ = gameKey(app.cards_[0].game);
    app.game_music_requested_ = true;
    // Hidden/unfocused test window: tickGameMusic pauses in place without clearing game_music_key_.
    app.menu_open_ = true;
    app.tickGameMusic();
    if (!app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(app.cards_[0].game))
        return 9120;
    app.menu_open_ = false;
    // Switching to desktop mode disables candidate and stops game music completely.
    app.desktop_mode_ = true;
    if (app.gameMusicCandidate() != nullptr) return 9125;
    app.tickGameMusic();
    if (!app.game_music_key_.empty() || app.audio_.gameMusicPaused()) return 9126;
    app.desktop_mode_ = false;

    // With a foreground window, Launchme's menu theme plays on non-game tiles (e.g. Library),
    // inside Settings, and in full-screen overlays (Profile), while staying suppressed on a
    // focused game until confirmed missing.
    {
        const auto saved_fg = app.overlay_backend_.foreground;
        app.overlay_backend_.foreground = [window] { return window; };
        app.settings_.game_music = true;
        app.runtime_started_ = true;
        app.desktop_mode_ = false;
        app.screen_ = ScreenMode::shelves;
        app.menu_open_ = false;
        app.profile_.open = false;

        // 1. Non-game Library tile on startup (game_music_since_ is epoch): theme plays immediately.
        Game lib_tile;
        lib_tile.kind = GameKind::all;
        lib_tile.name = L"Biblioteka";
        app.cards_.clear();
        app.cards_.push_back({lib_tile});
        app.selected_ = 0;
        app.game_music_key_.clear();
        app.game_music_since_ = {};
        app.game_music_missing_ = false;
        app.audio_.suppressMusic(true);
        if (app.gameMusicCandidate() != nullptr) return 9127;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed()) return 9128;

        // 2. Moving to a game suppresses Launchme's theme while game music takes over.
        Game g;
        g.kind = GameKind::steam;
        g.source = GameSource::steam;
        g.app_id = 367520;
        g.name = L"Hollow Knight";
        g.installed = true;
        app.cards_.clear();
        app.cards_.push_back({g});
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed()) return 9129;

        // 3. Opening Settings over a game pauses game music and lets Launchme's theme play.
        app.openSettings();
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9130;
        app.screen_ = ScreenMode::shelves;

        // 4. Profile over shelves suppress game music candidate and play Launchme's theme once settled.
        app.screen_ = ScreenMode::shelves;
        app.profile_.open = true;
        if (app.gameMusicCandidate() != nullptr) return 9131;
        app.tickGameMusic();
        app.game_music_since_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(500);
        app.tickGameMusic();
        if (app.audio_.musicSuppressed()) return 9132;
        app.profile_.open = false;

        // 5. Moving back from a game to the Library tile fades Launchme's theme in after 350 ms.
        app.cards_.clear();
        app.cards_.push_back({g});
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed()) return 9133;
        app.cards_.clear();
        app.cards_.push_back({lib_tile});
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed()) return 9134; // Brief settle prevents flicker when scrolling past.
        app.game_music_since_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(500);
        app.tickGameMusic();
        if (app.audio_.musicSuppressed()) return 9135;

        // 6. Calling stopGameMusic() (e.g. emulation intro or low-memory release while a game runs)
        // clears game_music_key_/requested so returning to the same focused game reloads its music.
        app.cards_.clear();
        app.cards_.push_back({g});
        app.tickGameMusic();
        app.game_music_since_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(500);
        app.tickGameMusic();
        if (!app.game_music_requested_ || app.game_music_key_ != gameKey(g)) return 9136;
        app.stopGameMusic(true);
        if (!app.game_music_key_.empty() || app.game_music_requested_ || app.game_music_missing_) return 9137;
        app.tickGameMusic();
        if (app.game_music_key_ != gameKey(g) || app.game_music_requested_) return 9138;
        app.game_music_since_ = std::chrono::steady_clock::now() - std::chrono::milliseconds(500);
        app.tickGameMusic();
        if (!app.game_music_requested_) return 9139;

        // 7. Context menus, Properties/Metadata, File Browser, game Artwork and Crop opened from a
        // game keep that game's soundtrack active instead of muting or switching to the default theme.
        app.screen_ = ScreenMode::details;
        app.cards_.clear();
        app.cards_.push_back({g});
        app.selected_ = 0;
        app.game_music_key_ = gameKey(g);
        app.game_music_requested_ = true;
        app.game_music_missing_ = false;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused()) return 9140;

        app.menu_open_ = true;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(g)) return 9141;
        app.menu_open_ = false;

        app.custom_editor_.open = true;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(g)) return 9142;

        app.desktop_meta_.open = true;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(g)) return 9143;
        app.desktop_meta_.open = false;

        app.file_browser_.open = true;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(g)) return 9144;
        app.file_browser_.open = false;
        app.custom_editor_.open = false;

        // Game artwork browser and crop opened from Details keep the game's soundtrack uninterrupted.
        app.artwork_return_ = ScreenMode::details;
        app.artwork_state_ = {};
        app.artwork_state_.game = g;
        app.screen_ = ScreenMode::artwork;
        if (!app.gameMusicCandidate() || gameKey(*app.gameMusicCandidate()) != gameKey(g)) return 9145;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(g)) return 9146;

        app.crop_return_ = ScreenMode::artwork;
        app.crop_state_ = {};
        app.crop_state_.game = g;
        app.screen_ = ScreenMode::crop;
        if (!app.gameMusicCandidate() || gameKey(*app.gameMusicCandidate()) != gameKey(g)) return 9147;
        app.tickGameMusic();
        if (!app.audio_.musicSuppressed() || app.audio_.gameMusicPaused() || app.game_music_key_ != gameKey(g)) return 9148;

        // 8. The same editors/pickers opened from Settings keep Launchme's default theme playing.
        app.screen_ = ScreenMode::settings;
        app.custom_editor_.open = true;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9149;
        app.file_browser_.open = true;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9150;
        app.file_browser_.open = false;
        app.custom_editor_.open = false;

        app.artwork_return_ = ScreenMode::settings;
        app.artwork_state_ = {};
        app.artwork_state_.game = g;
        app.screen_ = ScreenMode::artwork;
        if (app.gameMusicCandidate() != nullptr) return 9151;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9152;

        app.crop_return_ = ScreenMode::artwork;
        app.crop_state_ = {};
        app.crop_state_.game = g;
        app.screen_ = ScreenMode::crop;
        if (app.gameMusicCandidate() != nullptr) return 9153;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9154;

        app.artwork_return_ = ScreenMode::shelves;
        app.artwork_state_ = {};
        app.artwork_state_.wallpaper = true;
        app.screen_ = ScreenMode::artwork;
        if (app.gameMusicCandidate() != nullptr) return 9155;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9156;

        app.screen_ = ScreenMode::shelves;
        app.theme_.open = true;
        app.tickGameMusic();
        if (app.audio_.musicSuppressed() || !app.audio_.gameMusicPaused()) return 9157;
        app.theme_.open = false;

        // 9. Mutual exclusion between Launchme's theme and a game soundtrack: outgoing track always
        // fades to silence and stops before the incoming track becomes audible (never two at once).
        if (app.audio_.engine_) {
            const auto silentClip = [] {
                AudioClip clip;
                const WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0};
                clip.format.resize(sizeof(format));
                memcpy(clip.format.data(), &format, sizeof(format));
                clip.samples.resize(48000); // 500 ms of silence.
                return clip;
            };
            auto& audio = app.audio_;
            audio.skipBoot();
            audio.clearMusic();
            audio.clearGameMusic(true);
            audio.resumeMusic();
            audio.setMusicLevel(0.15f);
            audio.setGameMusicLevel(0.6f);
            audio.suppressMusic(false);
            audio.pauseGameMusic(false);
            audio.setMusic(silentClip());
            for (int i = 0; i < 40; ++i) audio.update(0.02f);
            if (!audio.music_running_ || audio.music_volume_ <= 0.01f) return 9158;

            // Transition theme -> game soundtrack: never both audible simultaneously.
            audio.suppressMusic(true);
            audio.setGameMusic(silentClip());
            for (int i = 0; i < 60; ++i) {
                audio.update(0.02f);
                if (audio.music_volume_ > 0.0005f && audio.game_music_volume_ > 0.0005f) return 9159;
            }
            if (audio.music_running_ || audio.music_volume_ != 0.0f || !audio.game_music_running_ || audio.game_music_volume_ <= 0.01f)
                return 9160;

            // Transition game soundtrack -> theme: never both audible simultaneously.
            audio.pauseGameMusic(true);
            audio.suppressMusic(false);
            for (int i = 0; i < 60; ++i) {
                audio.update(0.02f);
                if (audio.music_volume_ > 0.0005f && audio.game_music_volume_ > 0.0005f) return 9161;
            }
            if (audio.game_music_running_ || audio.game_music_volume_ != 0.0f || !audio.music_running_ || audio.music_volume_ <= 0.01f)
                return 9162;

            // Even if both targets are enabled at once, game music takes priority without overlap.
            audio.pauseGameMusic(false);
            for (int i = 0; i < 60; ++i) {
                audio.update(0.02f);
                if (audio.music_volume_ > 0.0005f && audio.game_music_volume_ > 0.0005f) return 9163;
            }
            if (audio.music_running_ || audio.music_volume_ != 0.0f || !audio.game_music_running_ || audio.game_music_volume_ <= 0.01f)
                return 9164;

            audio.clearGameMusic(true);
            audio.clearMusic();
        }

        app.overlay_backend_.foreground = saved_fg;
        app.game_music_key_.clear();
        app.game_music_requested_ = false;
        app.game_music_missing_ = false;
    }

    // Prefetching queues at most the 16 most recently played public games in recency order.
    {
        auto seen_mutex = std::make_shared<std::mutex>();
        auto prefetched = std::make_shared<std::vector<std::string>>();
        app.game_music_resolve_ = [seen_mutex, prefetched](const game_music::ResolveOptions& opts) {
            std::lock_guard lock(*seen_mutex);
            prefetched->push_back(opts.cache_key);
            return game_music::ResolveResult{};
        };
        app.runtime_started_ = true;
        app.grouped_library_.clear();
        app.categories_.clear();
        for (int i = 1; i <= 24; ++i) {
            Game g;
            g.kind = GameKind::steam;
            g.source = GameSource::steam;
            g.app_id = static_cast<uint32_t>(1000 + i);
            g.name = L"Recent Game " + std::to_wstring(i);
            g.installed = true;
            g.last_played = static_cast<uint64_t>(i * 100); // 24 is most recent.
            app.grouped_library_.push_back(std::move(g));
        }
        app.prefetchGameMusic(true);
        const auto deadline = GetTickCount64() + 4000;
        while (GetTickCount64() < deadline) {
            {
                std::lock_guard lock(*seen_mutex);
                if (prefetched->size() >= 16) break;
            }
            Sleep(10);
        }
        app.cancelGameMusicPrefetch();
        std::lock_guard lock(*seen_mutex);
        if (prefetched->size() != 16) return 9122;
        if (prefetched->front() != gameCacheKey(app.grouped_library_[23]) ||
            prefetched->back() != gameCacheKey(app.grouped_library_[8])) return 9123;
    }

    return 0;
}
