// Member fields of Launcher, part 1 (included inside class Launcher).
    struct Category {
        std::wstring title;
        std::vector<Game> games;
        size_t selected = 0;
        std::string id;
    };
    // Encoded artwork in RAM, shared with the renderer (never copied per bind). Null = none.
    struct CachedArt {
        ImageBytes cover, logo, hero;
        ImageBytes poster, landscape, disc;
        CropFocus focus;
        CropFocus hero_focus; // The part of the background a screen shows ("Popraw kadr" on Tło).
        HeroTone hero_tone = HeroTone::full;
    };
    struct CachedArtBytes {
        size_t operator()(const CachedArt& art) const {
            return imageSize(art.cover) + imageSize(art.logo) + imageSize(art.hero) + imageSize(art.poster) + imageSize(art.landscape) + imageSize(art.disc);
        }
    };
    // RAM budget of art_: past it, least recently used artwork of cards that are not bound
    // on screen is dropped and later read again from the disk cache (a worker, no network; the
    // system's file cache usually has it, and Kompresja grafik keeps the decoded blocks on disk too).
    static constexpr size_t art_budget = size_t{64} << 20;
    // Called after art_ grows: trims it to the budget and lets dropped keys be requested again.
    void trimArt();
    void forgetArtRequests(const std::vector<std::string>& keys); // Dropped from art_: requestable again.
    // System → Wydajność → Tryb niskiego zużycia RAM (src/app/memory.cpp). applyLowMemory passes
    // the setting to the renderer, art_ and the browser window.
    static constexpr size_t low_memory_art_budget = size_t{32} << 20;
    void applyLowMemory();
    void applyDownloadLimit(); // System → Limit prędkości pobierania (src/net/download_limit.hpp).
    // Every frame: the launcher behind a game (its window in front on this monitor, covering it) or
    // minimized for release_delay gives its graphics and artwork back (releaseMemory); in front
    // again, the next paint builds them anew (restoreMemory). Lost art slots are bound again.
    static constexpr uint64_t memory_release_delay_ms = 8000, memory_cold_delay_ms = 120000; // The second one without the low memory mode.
    static constexpr size_t warm_art_budget = size_t{12} << 20;
    bool memory_warm_ = false; // Out of view: only the pictures around the focus are left (enterWarm).
    void enterWarm();
    void leaveWarm();
    void pollMemory();
    bool launcherHidden() const;
    void releaseMemory();
    void restoreMemory();
    // Low memory: background pictures only around the focused card (Flix's first row keeps its capsules').
    void releaseFarHeroes();
    void bindStripHero(size_t index);
    bool memory_released_ = false;
    uint64_t memory_hidden_since_ = 0;
    // A game in front for a while, whatever the low memory mode (memory.cpp): background priority,
    // 10 Hz frames, nothing painted.
    static constexpr uint64_t background_delay_ms = 3000;
    void pollBackgroundMode(bool behind_game);
    bool background_mode_ = false;
    uint64_t background_since_ = 0;
    // The frame clock's bound (main.cpp): the full rate while anything moves or was touched lately,
    // 60 Hz after 3 s of a still screen, 30 Hz after 20 s, 10 Hz behind a game (end of tick()).
    int frame_limit_ = 240;
    std::chrono::steady_clock::time_point still_since_ = std::chrono::steady_clock::now();
    std::function<HWND()> foreground_window_; // Tests: the window in front; GetForegroundWindow otherwise.
#ifdef LAUNCHME_UI_TEST
    std::function<void(ViewContext&)> context_for_test_; // What a frame shows, changed just before it is drawn.
    // UI tests feed pads through controller(PadReading): the machine's own pads (a stick something
    // rests on) reach tick() only in a run that asks for them, the performance profile.
    bool real_pads_ = false;
#endif
    void startArtworkWorkers(bool network = true); // Tests can run the actual disk lane alone.
    // The screensaver's slideshow (screensaver_state.hpp).
    using ScreensaverItem = launcher_state::ScreensaverItem;
    using ScreensaverState = launcher_state::ScreensaverState;
    void startScreensaver(std::optional<AppSettings::ScreensaverStyle> forced_style = {}, std::optional<Game> priority_game = {});
    // `woken`: ended by input, whose remaining messages the gate keeps swallowing.
    void stopScreensaver(bool woken);
    void updateScreensaver(std::chrono::steady_clock::time_point now, float dt);
    void screensaverAssign(ScreensaverItem& item, const std::string& wanted = {});
    bool screensaverCanOpen() const;  // A: the game on screen has fully faded in and nothing sits over the launcher.
    bool screensaverCanStep() const;  // LB/RB, Left/Right: more than one game and the current one is shown.
    void screensaverStep(bool forward);
    screensaver::PadActions screensaverPadActions() const;
    void screensaverPlayCachedMusic(const std::string& key);
    bool screensaverVerdict(screensaver::Verdict verdict);
    screensaver::View screensaverView() const;
    bool windowWatched() const { return foreground_(hwnd_); }
    bool textEntry() const;

    HWND hwnd_ = nullptr;
    ActionExecutor execute_ = executeGameAction;
    // steam.exe for Ciche uruchamianie Steam (registry + one file check, at launch time); tests inject a path.
    std::filesystem::path (*steam_executable_)() = installedSteamExecutable;
    mutable std::filesystem::path (*steam_seen_by_)() = nullptr; // emptyLibraryReason's last look: with which of these, when, found.
    mutable uint64_t steam_seen_at_ = 0;
    mutable bool steam_seen_ = false;
    // Steam accounts and installs (src/library/steam_accounts.hpp); tests replace each backend.
    std::function<std::vector<steam_accounts::Account>()> steam_accounts_ = [] { return steam_accounts::loginUsers(findSteamRoot()); };
    mutable std::vector<steam_accounts::Account> steam_accounts_cache_; // Remembered ones, refreshed every few seconds.
    mutable uint64_t steam_accounts_cache_at_ = 0;
    const std::vector<steam_accounts::Account>& rememberedSteamAccounts() const;
    std::vector<uint64_t> steamAccountChoices(const Game& game) const; // 0 (default), then the remembered accounts.
    std::wstring steamAccountLabel(const Game& game) const;
    void cycleSteamAccount(const Game& game);
    std::function<std::vector<steam_accounts::Folder>()> steam_libraries_ = [] { return steam_accounts::libraryFolders(findSteamRoot()); };
    // The game's record in Steam's app cache: its folder's name and its size (a worker thread; the file is large).
    std::function<std::optional<steam_appinfo::App>(uint32_t)> steam_app_record_ = [](uint32_t id) -> std::optional<steam_appinfo::App> {
        auto apps = steam_appinfo::read(findSteamRoot(), [id](uint32_t app) { return app == id; });
        if (!apps || apps->empty()) return {};
        return std::move(apps->front());
    };
    // Closes Steam and makes it sign in to `account` when it next starts (a worker thread).
    std::function<bool(const steam_accounts::Account&)> steam_switcher_ = [](const steam_accounts::Account& account) {
        const auto root = findSteamRoot();
        return steam_accounts::shutdownSteam(steamExecutable(root), std::chrono::seconds(45)) && steam_accounts::prepareSignIn(root, account);
    };
    // Queues the game's install live through Steam's CEF port (zero restart) when available; otherwise
    // falls back to putting the install stub into `library` and (re)starting Steam (a worker thread).
    std::function<bool(const Game&, const std::filesystem::path&, uint64_t)> steam_installer_ =
        [](const Game& game, const std::filesystem::path& library, uint64_t owner) {
            const auto root = findSteamRoot();
            const auto exe = steamExecutable(root);
            if (exe.empty()) return false;
            const bool running = steam_accounts::runningSteamProcess() != 0;
            if (running && steam_sync::installApp(root, game.app_id, library)) return true;
            if (running && !steam_accounts::shutdownSteam(exe, std::chrono::seconds(45))) return false;
            const bool written = steam_accounts::writeInstallManifest(library, game.app_id, game.name, exe, owner);
            return steam_accounts::startSteam(exe) && written;
        };
    bool steam_switch_pending_ = false;
    uint32_t steam_switch_generation_ = 0, steam_install_generation_ = 0;
    // EA library import from a pasted sign-in page; tests replace the network backend.
    std::function<ea::Import(const std::string&)> ea_importer_ = [](const std::string& pasted) {
        return ea::importLibrary(pasted, [](const std::wstring& url, const std::wstring& headers, const std::string& body) {
            return httpPostPrivate(url, headers, body, 8 * 1024 * 1024);
        });
    };
    WebImportState ea_import_, battlenet_import_;
    std::shared_ptr<std::atomic_bool> alive_ = std::make_shared<std::atomic_bool>(true);
    std::shared_ptr<std::atomic_uint32_t> friends_token_ = std::make_shared<std::atomic_uint32_t>(0);
    std::function<std::vector<uint8_t>(const FriendInfo&)> fetch_friend_avatar_; // Tests: no network.
    std::function<std::vector<uint8_t>(const std::wstring&)> fetch_discord_picture_; // Tests: without it none is asked for.
    std::function<std::string(uint64_t)> fetch_friend_profile_; // Tests: a profile's ?xml=1 page without the network.
    // The public profiles' presence read for Aurelia's silent roster, kept two minutes: opening the friends
    // again asks Steam only for the friends not read lately (the workers share it, hence the lock).
    struct FriendPresenceCache {
        std::mutex lock;
        std::unordered_map<uint64_t, std::pair<std::chrono::steady_clock::time_point, ProfilePresence>> entries;
    };
    std::shared_ptr<FriendPresenceCache> friend_presence_cache_ = std::make_shared<FriendPresenceCache>();
    std::shared_ptr<std::atomic_uint32_t> metadata_token_ = std::make_shared<std::atomic_uint32_t>(0);
    std::shared_ptr<std::atomic_uint32_t> pc_token_ = std::make_shared<std::atomic_uint32_t>(0);
    std::shared_ptr<JobQueue> jobs_ = std::make_shared<JobQueue>();
    std::shared_ptr<StoreQueue> store_jobs_ = std::make_shared<StoreQueue>();
    std::shared_ptr<plugins::Queue> plugin_jobs_ = std::make_shared<plugins::Queue>();
    plugins::Snapshot plugins_;
    std::vector<plugins::Action> plugin_menu_, plugin_widgets_;
    std::vector<std::wstring> plugin_widget_text_;
    std::string catalog_plugin_;
    plugin_ui::Page plugin_page_;
    bool plugin_drawer_active_ = false;
    std::string plugin_page_action_;
    bool stores_open_ = false, stores_opening_ = false; // The page was opened through the Stores entry / is being.
    int store_tab_ = 0;
    launcher_state::StoreHub store_hub_;
    launcher_state::Recomps recomps_;
    launcher_state::Romm romm_;
    std::optional<BatteryStatus> device_battery_;
    std::optional<int> device_wifi_;
    uint64_t device_status_at_ = 0;
    bool device_status_busy_ = false, device_status_fixed_ = false; // fixed: UI tests set the state themselves.
    struct HomeInside {
        std::string category;   // The row's; empty: none open.
        Game tile;
        size_t at = 0;          // The tile's place in the row.
        std::wstring title;     // The row's own, and its own tiles, while the list stands there.
        std::vector<Game> games;
    } home_inside_;
    // The Blades home: the first blade's tiles and their focus (-1: the games have it), and the blades' motion.
    std::vector<places::Tile> places_;
    int place_focus_ = -1, place_last_ = -1;
    places::Page blade_page_ = places::Page::home; // The open page of tiles; category_ is 0 meanwhile.
    uint64_t blade_friends_at_ = 0; // When the friends were last asked for by their page.
    uint64_t places_at_ = 0;
    std::string place_shot_id_;
    ImageBytes place_shot_; // The newest screenshot.
    bool place_scan_ = true; // Tests: no look through the disk for screenshots.
    struct BladeMotion {
        struct Tab { std::string key; std::wstring title; size_t category = 0; bool left = false, shown = false; float from = 0, to = 0; places::Page page = places::Page::home; };
        std::vector<Tab> tabs;
        std::optional<Tab> leaving;
        std::string open;
        float width = 0, progress = 1;
        float x(const Tab& tab) const;
    } blade_motion_;
    launcher_state::Phone phone_; // launchme on the phone (phone.cpp).
    std::function<romm::Services()> romm_services_; // Tests: a server without the network.
    launcher_state::EmulatorSetup emu_setup_;
    std::function<nxnative::Machine()> switch_machine_; // Tests: another Mac than this one, and nothing looked for on the disk.
    recomp::Download recomp_download_; // Tests: the catalogue without the network, and the installer's outside effects.
    std::function<recomp::Services(std::function<bool()>, std::function<void(const recomp::Progress&)>)> recomp_services_;
    // The Stores' built-in tabs' outside world; UI tests answer in its place (empty: the real one).
    promos::Get promos_get_;
    std::function<promos::Region()> promos_region_;
    std::function<launchers::Machine()> launcher_machine_;
    std::function<launchers::Probe()> launcher_probe_;
    std::function<std::vector<std::filesystem::path>()> launcher_prefixes_;
    std::function<launcher_install::Backend()> launcher_backend_;
    std::function<std::filesystem::path(const std::wstring&)> launcher_new_prefix_;
    std::function<std::vector<uint8_t>(const std::string&)> store_hub_image_;
#ifdef _WIN32
    bool launcher_windows_ = true;
#else
    bool launcher_windows_ = false;
#endif
    std::vector<Game> plugin_page_games_;
    uint32_t plugin_epoch_ = 0;
    std::map<std::string, std::vector<plugins::Download>> plugin_downloads_;
    std::map<std::string, uint32_t> plugin_download_pending_;
    uint64_t plugin_download_poll_at_ = 0;
    std::map<std::string, download_art::Target> download_art_targets_;
    std::map<std::string, std::pair<download_art::Target, Game>> download_art_queue_;
    std::map<std::string, uint64_t> download_art_retry_at_;
    std::string download_art_active_;
    uint64_t download_art_poll_at_ = 0;
    // "Dodano do kolejki pobierania" once per download: a title announced, and when it was last in Pobierania
    // (GetTickCount64). A transfer that drops out of a source's report for a moment is not announced again.
    std::map<std::wstring, uint64_t> download_announced_;
    std::unordered_map<std::string, float> download_bars_; // Pobierania: each game's bar as drawn (tickDownloadBars).
    downloads_ui::TelemetryTracker download_telemetry_;
    downloads_ui::StorageSummary download_storage_;
    std::vector<downloads_ui::StorageSummary> download_storage_drives_;
    uint64_t download_telemetry_at_ = 0;
    uint64_t download_storage_at_ = 0;
    bool download_storage_busy_ = false;
    bool download_storage_override_ = false; // Tests: inject synthetic StorageSummary without reading the host disk.
    std::function<std::vector<uint8_t>(const download_art::Target&)> download_art_fetch_; // Offline test backend.
    uint32_t plugin_command_generation_ = 0;
    uint32_t plugin_refresh_generation_ = 0; // The page refresh in flight (plugin_refresh_pending_).
    uint64_t plugin_page_refresh_at_ = 0;    // Next periodic refresh of the open page (Page::refresh).
    uint32_t plugin_library_generation_ = 0;
    std::map<std::string, std::vector<uint32_t>> plugin_library_ids_;
    uint64_t plugin_library_poll_at_ = 0;
    uint64_t plugin_library_poll_until_ = 0;
    std::unordered_map<uint32_t, std::wstring> plugin_library_pending_names_;
    bool plugins_busy_ = false, plugin_command_pending_ = false, plugin_refresh_pending_ = false;
    std::function<std::filesystem::path(HWND)> pick_plugin_; // Tests only; empty = the launcher's file picker.
    // Tests: a download's file, a game's log folder (Opcje uruchamiania's "…"); default: the file manager.
    std::function<bool(const std::filesystem::path&)> reveal_download_;
    std::shared_ptr<ArtworkBrowserQueue> artwork_jobs_ = std::make_shared<ArtworkBrowserQueue>();
    std::shared_ptr<MusicQueue> music_jobs_ = std::make_shared<MusicQueue>();
    std::shared_ptr<GameActivityQueue> game_activity_jobs_ = std::make_shared<GameActivityQueue>();
    std::shared_ptr<RunningScanQueue> running_scan_ = std::make_shared<RunningScanQueue>();
    std::shared_ptr<WakeSignal> steam_apps_wake_ = std::make_shared<WakeSignal>(); // Shutdown of the Steam Apps registry watch.
    ULONGLONG foreground_scan_at_ = 0; // foregroundChanged(): the next scan it may schedule.
    std::vector<std::string> running_candidate_keys_; // Keys of running_scan_->candidates.
    std::vector<std::pair<std::string, std::filesystem::path>> overlay_rom_ids_; // ROM games handed to overlay_monitor_ (key, ROM).
    uint32_t running_version_ = 0;                     // running_scan_->version, read on the UI thread.
    std::shared_ptr<DashboardQueue> dashboard_jobs_ = std::make_shared<DashboardQueue>();
    std::shared_ptr<ScreensaverQueue> saver_jobs_ = std::make_shared<ScreensaverQueue>();
    std::shared_ptr<AchievementsQueue> achievement_jobs_ = std::make_shared<AchievementsQueue>();
    achievements_ui::State achievements_;
    std::vector<char> achievement_icons_requested_; // Per row.
    LibraryPreview preview_;
    ScreensaverState saver_;
    screensaver::InputGate saver_gate_; // Outlives a run: the waking input's tail is swallowed after it.
    uint32_t saver_seed_ = 0;           // Shuffle seed; 0 = from the clock. Tests pin it.
    bool saver_watched_ = true;         // Last frame's windowWatched(): refocus restarts the idle period.
    std::optional<std::pair<float, float>> saver_mouse_; // Last cursor position: real moves count as input.
    // Injectable so UI tests decide whether the window counts as watched.
    std::function<bool(HWND)> foreground_ = [](HWND window) { return GetForegroundWindow() == window && !IsIconic(window); };
    // Every worker thread is owned here; ~Launcher signals them, then joins within a budget.
    BackgroundWork work_;
    // The worker → UI path (worker_messages.hpp): copy it into a worker's lambda, call it with what
    // runs on the UI thread.
    UiPost uiPost() const { return {hwnd_, alive_}; }
    // `work` on a worker, its result to `done(app, result)` on the UI thread. A start that fails or a
    // `work` that throws still reaches `done`, with nullopt: a busy or pending flag set before the
    // call is always cleared. `done` runs only while the launcher lives; check generations there.
    template <class Work, class Done> bool runOnWorker(Work work, Done done) {
        using Result = std::invoke_result_t<Work&>;
        const auto post = uiPost();
        const auto finished = std::make_shared<Done>(std::move(done));
        return work_.start([post, finished, work = std::move(work)]() mutable {
            auto result = std::make_shared<Result>(work());
            post([finished, result](Launcher& app) { (*finished)(app, std::optional<Result>(std::move(*result))); });
        }, [post, finished](std::exception_ptr) {
            post([finished](Launcher& app) { (*finished)(app, std::optional<Result>{}); });
        });
    }
    // For a work_.start with messages of its own: `undo(app)` on the UI thread when the work throws or cannot start, so
    // that a busy or pending flag never stays set.
    template <class Undo> std::function<void(std::exception_ptr)> workFailed(Undo undo) {
        return [post = uiPost(), undo](std::exception_ptr) { post([undo](Launcher& app) mutable { undo(app); }); };
    }
    std::map<std::string, GameSession> game_sessions_;
    bool overlay_layered_ = false, overlay_was_compat_ = false; // The composed overlay failed here; the last one made was a plain window.
    std::string overlay_started_key_; // Of them, the one the overlay was told of (tellStartedGame).
    Awake awake_ = Awake::none; // What keepAwake (power.hpp) was last told.
    QuickResumeBackend quick_resume_;
    // RAM and VRAM of the games in both lists of Przełącz grę, by game key, read again every few seconds while one is shown.
    std::map<std::string, game_memory::Usage> game_memory_;
    bool game_memory_busy_ = false;
    uint64_t next_game_memory_ = 0;
    std::vector<std::string> suspended_order_; // The game suspended last at the end.
    bool frozen_state_readable_ = true; // Never overwrite a journal that failed recovery.
    std::optional<int> exit_prompt_; // Selected exit_prompt::Choice while asking.
    // The same three-button prompt also asks whether downloaded videos follow a new video folder.
    // remove: "Usuń z biblioteki" of a user-added game (remove_game_); its file stays on disk.
    // delete_collection: an own collection's trash (Ustawienia → Biblioteka → Kolekcje); its key.
    enum class PromptKind { exit, move_videos, uninstall, uninstall_prefix, steam_game_save, remove, restore_saves, cloud_saves, delete_collection, exclude, forget_search, blocking_games, dualsense_bt, steam_controller, fullscreen };
    BlockedAction blocked_action_ = BlockedAction::update;
    Game blocked_switch_game_;
    std::vector<BlockingGame> blocking_games_;
    Game remove_game_;
    std::vector<Game> exclude_selection_;
    std::function<void()> undo_; // The last change showUndo() offered to take back, until undo_until_.
    std::chrono::steady_clock::time_point undo_until_{};
    Game exclude_game_; // PromptKind::exclude: Wyklucz grę, asked first (Biblioteka → Co pokazywać → Wykluczone).
    std::string delete_collection_key_;
    Game uninstall_game_; // PromptKind::uninstall: the game Launchme itself would remove (Legendary, GOG silently).
    GameAction uninstall_silent_; // ...and for a GOG game, its Inno uninstaller with the silent switches.
    // Linux, PromptKind::uninstall_prefix: the game's Wine/Proton prefix, asked about after Odinstaluj,
    // and the titles of the other games that still use it (a shared prefix).
    std::filesystem::path uninstall_prefix_;
    std::vector<std::wstring> uninstall_prefix_users_;
    // Linux: the question about the game's prefix, when it has one on disk; false: nothing to ask
    // (Windows, no prefix), the caller uninstalls at once.
    bool askUninstallPrefix(const Game& game, const GameAction& silent);
    // Szczegóły → … → Odinstaluj (also the game's menu): Steam's own dialog, GOG's Inno uninstaller
    // silently after Launchme's question, the uninstaller another installer registered in Windows
    // (EA, Ubisoft, Battle.net, Amazon…), Legendary for games Launchme installed, else the store
    // client. Never a guess.
    bool canUninstall(const Game& game) const;
    void uninstallGame(const Game& game);
    // After the question, on a worker; `prefix` (Linux) is deleted too once the game is gone.
    void uninstallManagedGame(const Game& game, const GameAction& silent = {}, const std::filesystem::path& prefix = {});
    // Injectable: UI tests never read this PC's uninstall registry or start a real uninstaller.
    std::function<std::vector<InstalledProgram>()> installed_programs_ = installedPrograms;
    std::function<UninstallResult(const GameAction&, void*, const std::function<bool()>&)> silent_uninstall_ = runSilentUninstaller;
    PromptKind prompt_kind_ = PromptKind::exit;
    std::filesystem::path video_move_from_, video_move_to_;
    uint64_t video_move_bytes_ = 0;
    // Biblioteka → Folder filmów: a new folder (empty = default); asks to move the videos already there.
    void changeVideoFolder(const std::filesystem::path& folder);
    void moveVideoFolder(const std::filesystem::path& from, const std::filesystem::path& to);
    std::filesystem::path videoFolder() const;
    bool closing_ = false, close_ready_ = false, exit_black_painted_ = false;
    std::chrono::steady_clock::time_point close_started_{};
    std::shared_ptr<std::atomic_bool> solids_ready_ = std::make_shared<std::atomic_bool>(false); // prepareSolids() is done.
    float boot_logo_seconds_ = -1; // The logo's start animation (boot_video.cpp); < 0: none.
    bool boot_logo_preview_ = false, boot_logo_running_ = false, boot_logo_opened_ = false;
    float boot_logo_held_ = 0; // Seconds the logo waited for the home screen behind it.
    std::chrono::steady_clock::time_point boot_logo_frame_{};
    float exit_progress_ = 0; // One second, independent of the capped animation dt.
    std::wstring music_status_;
    uint32_t sound_generation_[4]{};
    bool boot_played_ = false;
    artwork_ui::State artwork_state_;
    std::unordered_map<std::string, std::wstring> workshop_cursors_;
    std::vector<std::filesystem::path> workshop_libraries_;
    // "Zmień grafikę": every gallery page seen while it is open (type, page, source) with the
    // thumbnails that arrived, so going back to Plakat after Tło shows it at once instead of asking
    // SteamGridDB and reading every thumbnail again. Freed when the browser closes.
    struct ArtworkPageCache {
        std::vector<GridAsset> assets;
        ArtworkProvider provider = ArtworkProvider::steamgriddb;
        GridSource source;
        bool more = false;
        std::wstring status;
        int last_page = 0;
        // Shared by the entries of one answer (the key it was asked by and the key it has now), so a
        // thumbnail that arrives later is there under both; the bytes are the renderer's own (no copy).
        struct Thumbnails {
            std::unordered_map<uint32_t, ImageBytes> pictures;
            std::unordered_map<uint32_t, std::shared_ptr<const animated_image::Frames>> animations; // Moving tiles.
        };
        std::shared_ptr<Thumbnails> thumbnails = std::make_shared<Thumbnails>();
    };
    std::unordered_map<std::string, ArtworkPageCache> artwork_pages_;
    std::string artwork_page_key_; // The page being shown (or loaded): its entry in artwork_pages_.
    std::string artworkPageKey() const;
    ratings::Map ratings_;
    rawg::Map rawg_metadata_;
    // Emulated shortcuts identified in ES-DE's gamelist.xml by ROM file (ScreenScraper data ES-DE
    // scraped). Details only; a RAWG identification the user confirmed always wins.
    std::unordered_map<std::string, GameDetails> emulation_metadata_;
    const GameDetails* localDetails(const Game& game) const;
    // Game videos (src/app/game_video.cpp): 3 s on an emulated game, then its ES-DE/ScreenScraper
    // video replaces the background and the music is ducked until focus moves on.
    std::unordered_map<std::string, std::wstring> emulation_names_;          // Titles matched by ROM file.
    std::unordered_set<std::string> manual_names_; // Of those, the ones the player picked in Zidentyfikuj grę: shown always.
    // Emulated games' identified titles (ROM matches when chosen, the player's picks always, a RAWG
    // identification), before the player's own titles from Edytuj metadane.
    void applyIdentifiedNames(std::vector<Game>& games) const;
    std::unordered_map<std::string, std::wstring> shortcut_original_names_;  // Shortcut names from shortcuts.vdf.
    bool renameShortcuts(); // emulation_names_ or the original names on shortcut_library_; true = changed.
    // ES-DE gamelist.xml changes (ES-DE scraped meanwhile): details and missing artwork reload.
    std::shared_ptr<EsdeWatch> esde_watch_ = std::make_shared<EsdeWatch>();
    std::chrono::steady_clock::time_point esde_watch_next_{};
    void watchEsde();
    std::wstring screenscraper_status_; // Last "Sprawdź połączenie" answer, shown under that row.
    bool screenscraper_testing_ = false;
    VideoPlayer video_player_;
    bool video_silent_ = false; // The playing video is a muted store trailer.
    bool video_has_audio_track_ = false; // The opened video file contains an audio stream.
    std::filesystem::path video_file_;
    std::string video_key_;
    std::chrono::steady_clock::time_point video_since_{};
    bool video_requested_ = false;
    uint32_t video_generation_ = 0;
    bool trailer_fullscreen_ = false;
    bool trailer_fullscreen_loading_audio_ = false;
    std::chrono::steady_clock::time_point trailer_fullscreen_since_{};
    bool swallow_next_char_ = false; // Consume WM_CHAR produced by a shortcut WM_KEYDOWN (e.g. F -> Search).
    std::vector<uint8_t> video_frame_;
    const Game* videoCandidate() const;
    bool hideGameBackground() const;
    AppSettings::ShowcaseGround showcaseGround() const; // Behind the box: as chosen, but never a game background the player hides.
    bool trailerByTitle(const Game& game) const;        // Another store's PC game: the Steam trailer of its title.
    bool nintendoSwitchTrailer(const Game& game) const; // Switch / Switch 2: nintendo.com first, before ScreenScraper and Steam.
    void requestVideoLookup(const Game& game, const std::string& key, bool force_audio);
    void tickVideo(bool& needs_paint);
    void stopVideo();
    bool videoHasAudibleSound() const;
    std::string game_music_key_;
    std::chrono::steady_clock::time_point game_music_since_{};
    bool game_music_requested_ = false;
    bool game_music_missing_ = false; // Confirmed no audio for game_music_key_: allow menu theme fallback.
    bool ytdlp_busy_ = false;
    // yt-dlp's versions, read once a session when its row shows (checkYtDlpVersion): installed, latest on GitHub.
    std::string ytdlp_version_, ytdlp_latest_;
    bool ytdlp_checked_ = false, ytdlp_check_done_ = false;
    std::shared_ptr<std::atomic_uint64_t> game_music_generation_ = std::make_shared<std::atomic_uint64_t>(0);
    std::shared_ptr<std::atomic_uint64_t> game_music_prefetch_generation_ = std::make_shared<std::atomic_uint64_t>(0);
    std::shared_ptr<std::atomic_bool> game_music_foreground_busy_ = std::make_shared<std::atomic_bool>(false);
    std::string game_music_prefetch_signature_;
    std::function<game_music::ResolveResult(const game_music::ResolveOptions&)> game_music_resolve_;
    std::wstring gameMusicTitle(const Game& game) const; // What its soundtrack is looked up by.
    bool gameMusicEligible(const Game& game) const;      // A game of the library that can have one.
    static AudioClip decodeGameMusicFile(const std::filesystem::path& file, const std::function<bool()>& cancelled);
    // Właściwości gry → Muzyka (game_music_tab.cpp): its searches' and picks' generation, the listening one's
    // (shared with its worker), a track listened to there (tickGameMusic leaves the music to it), yt-dlp for tests.
    uint64_t music_tab_generation_ = 0;
    std::shared_ptr<std::atomic_uint64_t> music_tab_play_ = std::make_shared<std::atomic_uint64_t>(0);
    bool music_preview_ = false;
    game_music::RunProcess music_tab_run_;
    game_music::RunProcess musicTabRunner() const;
    std::filesystem::path musicTabYtDlp() const;
    void musicTabOpen();
    void musicTabLoad();
    void musicTabStop();
    void musicTabClose();
    void musicTabSearch();
    void musicTabPlay(const std::string& id);
    void musicTabUse(int row);
    void musicTabForget();
    void musicTabAccept();
    bool gameMusicScreen(ScreenMode screen) const;
    const Game* gameMusicCandidate() const;
    void tickGameMusic();
    void stopGameMusic(bool immediate = false);
    std::vector<std::string> gameMusicSharedKeys(const Game& game) const; // Its other copies' cache keys (one soundtrack for all).
    void prefetchGameMusic(bool force = false);
    void cancelGameMusicPrefetch();
    std::filesystem::path gameMusicYtDlpProgram() const;
    void installGameMusicYtDlp(bool quiet = false);
    void checkYtDlpVersion(); // In the background, once (ytdlp_checked_); the settings row shows Aktualny or Aktualizuj.
    bool ratings_started_ = false;
    // Uzupełniaj opisy w tle: a pass is under way (background_identify.cpp); its worker clears it.
    std::shared_ptr<std::atomic_bool> background_identify_running_ = std::make_shared<std::atomic_bool>(false);
    // Games being identified now (gameKey), in the background or by Zidentyfikuj grę: a spinner after their name.
    std::unordered_set<std::string> identifying_;
    uint32_t ratings_generation_ = 0;
    std::shared_ptr<std::atomic_bool> ratings_alive_ = std::make_shared<std::atomic_bool>(true);
    identify_ui::State identify_state_;
    std::shared_ptr<std::atomic_uint32_t> identify_token_ = std::make_shared<std::atomic_uint32_t>(0);
    crop_ui::State crop_state_;
    std::shared_ptr<std::atomic_uint32_t> crop_token_ = std::make_shared<std::atomic_uint32_t>(0);
    ScreenMode crop_return_ = ScreenMode::shelves;
    size_t crop_return_selected_ = 0;
    float crop_return_scroll_ = 0;
    std::vector<Game> crop_games_;
    ScreenMode artwork_return_ = ScreenMode::shelves;
    size_t artwork_return_selected_ = 0;
    float artwork_return_scroll_ = 0;
    std::unordered_map<std::string, uint32_t> art_revisions_;
    std::vector<Game> store_results_, detail_games_;
    GameDetails details_;
    bool store_loading_ = false, details_loading_ = false;
    bool detail_catalog_ = false, details_requested_ = false;
    bool detail_catalog_available_ = false;
    int detail_action_ = 0;
    int detail_column_ = 0; // Details: the left-column button to return to from the info column.
    std::wstring store_status_;
    ScreenMode detail_return_ = ScreenMode::store;
    size_t detail_return_selected_ = 0;
    float detail_return_scroll_ = 0;
    // A plugin's page opened over a library or a game's page (its command in the menu): where Back and "close" return.
    struct PluginReturn { ScreenMode screen; size_t selected; float scroll; };
    std::optional<PluginReturn> plugin_return_;
    AddRequests add_requests_;
    ULONGLONG next_install_poll_ = 0;
    std::vector<Category> categories_;
    // Rows the player keeps off the home screen (Biblioteka → Ekran główny i kolekcje, hidden_home_sections): still the
    // tabs of Wszystkie gry and the libraries their tiles open, in their home order.
    std::vector<Category> library_categories_;
    std::vector<std::string> category_order_; // The ids of both, in the home order (that page lists them so).
    const Game* collectionBackdrop(const Category& category);
    const Category* findCategory(const std::string& id) const; // categories_, then library_categories_.
    std::vector<Game> public_library_;
    std::map<GameSource, size_t> pc_source_counts_;
    std::vector<Game> installed_library_, uninstalled_library_;
    bool steam_owned_authoritative_ = false;
    ULONGLONG frozen_trim_at_ = 0;
    std::unordered_set<std::string> frozen_missed_devices_;
    bulk_covers_ui::State bulk_ui_;
    DualSenseBtState dualsense_;
    bool steam_offer_shown_ = false; // Obsługa DualSense przez Bluetooth (dualsense_bt.cpp).
    std::shared_ptr<bulk_covers::Control> bulk_control_;
    uint64_t bulk_generation_ = 0;
    std::vector<Game> bulk_games_;
    std::unordered_set<std::string> cover_searches_;
    void searchGameCovers(const Game& game);
    std::optional<bulk_covers::Operations> bulk_ops_; // Injected offline UI tests.
    std::unordered_set<uint32_t> completed_installs_;
    std::unordered_map<std::string, uint64_t> completed_install_order_, completed_install_at_;
    uint64_t completed_install_seq_ = 0;
    std::vector<Game> store_library_;
    std::vector<Game> store_private_library_;
    std::vector<StoreClient> pc_clients_;
    std::unique_ptr<gog::Service> gog_service_;
    std::unique_ptr<epic::Service> epic_service_;
    epic::Snapshot epic_state_;
    launcher_state::Giveaways giveaways_; // Epic's free games in the library (giveaways.cpp).
    bool epic_initial_ready_ = false, epic_enable_on_connect_ = false, epic_launch_pending_ = false;
    std::unique_ptr<amazon::Service> amazon_service_;
    amazon::Snapshot amazon_state_;
    bool amazon_enable_on_connect_ = false;
    std::unique_ptr<xbox_account::Service> xbox_service_;
    xbox_account::Snapshot xbox_state_;
    // Epic and GOG games with a newer build ("epic:<app>", "gog:<id>"; store_updates.cpp), the check's state.
    std::set<std::string> store_updates_;
    std::map<std::string, uint64_t> store_update_due_;
    uint64_t store_updates_at_ = 0;
    std::shared_ptr<std::atomic_bool> store_update_job_;
    bool xbox_enable_on_connect_ = false;
    gog::Snapshot gog_state_;
    gog_install_ui::State gog_install_ui_;
    std::unordered_set<std::string> completed_pc_installs_;
    bool gog_initial_ready_ = false;
    bool gog_enable_on_connect_ = false;
    std::shared_ptr<gog::Comet> gog_comet_;  // Comet for the game below (its session, then a grace).
    std::string gog_comet_key_;
    uint64_t gog_comet_generation_ = 0, gog_comet_retire_at_ = 0;
    gog::GalaxyServiceState gog_galaxy_service_state_ = gog::GalaxyServiceState::unknown;
    bool gog_galaxy_service_busy_ = false;
    std::filesystem::path gog_galaxy_service_exe_; // Linux: the stand-in, once fetched (for prefixes).
    std::function<bool()> soundtrack_playing_ = [this] { return audio_.soundtrackPlaying(); }; // Tests play nothing.
    std::shared_ptr<gog::Comet> gog_overlay_; // Windows: GalaxyOverlay.exe beside comet's game.
    // Is this PC a handheld (first start only); UI tests never read the real hardware.
    std::function<bool()> handheld_detect_ =
#ifdef LAUNCHME_UI_TEST
        [] { return false; };
#else
        handheld::detect;
#endif
    std::string gog_comet_product_;           // That game's GOG product ID.
    bool gog_overlay_busy_ = false;           // Being fetched.
    bool gog_overlay_wrapped_ = false;        // Linux: the game runs through galaxy-helper.
    // The overlay on disk, its download (comet's binary, the profile), its start for a game's process;
    // UI tests never download or start it.
    std::function<bool(const std::filesystem::path&)> gog_overlay_present_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&) { return false; };
#else
        [](const std::filesystem::path& root) {
            return gog::overlayInstalled(root / L"gog" / L"comet")
#ifndef _WIN32
                && gog::galaxyHelperInstalled(root)
#endif
                ;
        };
#endif
    std::function<bool(const std::filesystem::path&, const std::filesystem::path&, const std::function<bool()>&)> gog_overlay_download_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, const std::filesystem::path&, const std::function<bool()>&) { return false; };
#else
        [](const std::filesystem::path& comet, const std::filesystem::path& root, const std::function<bool()>& cancel) {
            return gog::downloadOverlay(comet, root / L"gog" / L"comet", cancel)
#ifndef _WIN32
                && !gog::prepareGalaxyHelper(root, cancel).empty()
#endif
                ;
        };
#endif
    std::function<std::shared_ptr<gog::Comet>(const std::filesystem::path&, uint32_t, std::string_view, std::wstring_view)> gog_overlay_start_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, uint32_t, std::string_view, std::wstring_view) { return std::shared_ptr<gog::Comet>{}; };
#else
        gog::startOverlay;
#endif
    // The service's state, its change (download, then UAC; true: done) and its download for prefixes;
    // UI tests never ask Windows, prompt or download.
    std::function<gog::GalaxyServiceState()> gog_galaxy_service_query_ =
#ifdef LAUNCHME_UI_TEST
        [] { return gog::GalaxyServiceState::missing; };
#else
        gog::galaxyServiceState;
#endif
    std::function<bool(const std::filesystem::path&, bool)> gog_galaxy_service_change_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, bool) { return false; };
#else
        [](const std::filesystem::path& root, bool install) {
            if (!install) return gog::removeGalaxyService();
            const auto exe = gog::prepareGalaxyService(root, [] { return false; });
            return !exe.empty() && gog::installGalaxyService(exe);
        };
#endif
    std::function<std::filesystem::path(const std::filesystem::path&, const std::function<bool()>&)> gog_galaxy_service_prepare_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, const std::function<bool()>&) { return std::filesystem::path{}; };
#else
        gog::prepareGalaxyService;
#endif
    // Fetches the pinned comet (gog::prepareComet); UI tests never download it.
    std::function<std::filesystem::path(const std::filesystem::path&, const std::function<bool()>&)> gog_comet_prepare_ =
#ifdef LAUNCHME_UI_TEST
        [](const std::filesystem::path&, const std::function<bool()>&) { return std::filesystem::path{}; };
#else
        gog::prepareComet;
#endif
    std::optional<GameSource> pc_source_;
    std::vector<Game> pc_library_;
    // Library of one console (openPlatform): its name, the games are platform_games_[name]; empty = none.
    std::wstring library_console_;
    // Library of one shelf category (Flix "Wszystkie" tile): its id, games and title; empty = none.
    std::string library_category_;
    std::vector<Game> category_library_;
    std::wstring category_library_title_;
    bool pc_scanning_ = false;
    bool pc_refresh_pending_ = false;
    // "Odśwież" pressed in Settings and what its library held then (refresh_feedback.cpp).
    struct RefreshAsk { settings_ui::Id id{}; GameSource source = GameSource::steam; size_t count = 0; uint64_t at = 0; uint32_t answers = 0; };
    std::optional<RefreshAsk> refresh_asked_;
    uint32_t steam_sync_answers_ = 0;
    bool pc_sources_detected_ = false; // First start: stores with installed games were switched on once.
    std::string crashed_plugin_; // The plugin whose code crashed the previous run: switched off at start.
    bool session_saved_ = false;  // saveSessionState() ran (Windows is ending the session).
    // The library is still arriving: Steam's first scan, or the first PC store scan when stores
    // are on (or not yet detected). "No games" is shown only after both.
    bool libraryLoading() const {
        return scanning_ || (!pc_initial_ready_ && (!settings_.enabled_pc_sources.empty() || !settings_.pc_sources_detected));
    }
    uint32_t pc_scan_generation_ = 0; // Completion identity, even when its result has been invalidated.
    std::function<PcLibraryMessage(const PcLibraryRequest&, const std::function<bool()>&)> read_pc_library_;
    bool battlenet_available_ = true;
    bool openbnet_building_ = false;
    bool openbnet_more_ = false;
    std::shared_ptr<std::atomic_bool> openbnet_pause_;
    bool ubisoft_unreadable_ = false; // Its account file is there but could not be read (Settings says so).
#ifdef _WIN32
    bool ubi_busy_ = false, ubi_enabling_ = false;
    std::wstring ubi_status_;
    std::shared_ptr<std::atomic_bool> ubi_job_;
    struct UbiSignIn;
    std::shared_ptr<UbiSignIn> ubi_sign_in_;
    void ubiAccount(bool login);
    void ubiForm();
    void ubiSubmit();
    void ubiClose();
    void ubiInstall(Game game);
    void ubiAccept();
    void ubiSettings();
    bool ubiActivate(const settings_ui::Row& row);
#endif
    bool ubisoft_account_ = false; // Ubisoft Connect's ownership cache was read in the last scan.
    ULONGLONG next_pc_poll_ = 0;
    std::vector<std::wstring> pc_scan_errors_;
    // User-added games: definitions (custom-games.json), found files by ID (absent = not
    // checked yet, treated as present) and the library games built from both.
    std::vector<custom_games::Entry> custom_games_;
    std::unordered_map<std::string, bool> custom_installed_;
    std::vector<Game> custom_library_;
    // Gry emulowane from the ROM folder (src/app/emulation_library.cpp): its games, launchme's own parsers
    // as the last scan found the setup, and the scan in flight.
    std::vector<Game> rom_library_;
    std::shared_ptr<const emulation_scan::Setup> emulation_setup_;
    uint64_t rom_scan_generation_ = 0;
    bool rom_scanning_ = false;
    // Tests: the computer the scan reads (a fixture folder, the registry off); empty: this one.
    std::function<emulation_scan::Environment()> emulation_environment_;
    bool romLibraryActive() const;     // The ROM folder's games replace SRM's emulated shortcuts.
    bool srmCollectionsHidden() const; // SRM's collections stay off the shelves (Emulacja or the ROM folder lists them).
    void startRomScan();
    void onRomScan(uint64_t generation, std::shared_ptr<const emulation_scan::Setup> setup, std::vector<Game> games);
    std::wstring emulationFolderSummary() const;
    GameAction emulationAction(const std::wstring& platform, const std::filesystem::path& rom, const std::wstring& command = {}) const;
    bool emulationSettingsChoose(const settings_ui::Row& row);
    bool emulationSettingsActivate(const settings_ui::Row& row);
    // Ustawienia → Biblioteka → Emulacja (src/app/emulation_settings.cpp): its tile, its page and a
    // system's page; games per system folder of the last scan; the other systems unfolded.
    void emulationSettingsRows();
    const emulation_scan::Rule* emulationRule(const std::string& key) const;
    std::wstring emulationSystemTitle(const std::wstring& system) const;
    std::wstring emulationFoundText(const emulation_scan::Rule& rule, const emulators::Found& found) const;
    std::map<std::wstring, size_t> rom_system_counts_;
    bool emulation_all_systems_ = false;
    // Biblioteka: the stores that are off wait in a fold ("Więcej platform"); open while this is set.
    bool platforms_all_ = false;
    bool rom_folder_notice_ = false; // A ROM folder picked in Dodaj grę: its count when the scan ends.
    std::wstring rom_rescan_system_;  // Szukaj gier ponownie on a system's page: its count when the scan ends.
    // Biblioteka → DRM-free → Gry dodane ręcznie (drm_free.cpp).
    void customGamesSettingsRows();
    // Dodaj grę → Wskaż folder (add_game.cpp): one game, a ROM folder, or a folder of games for DRM-free.
    void customEditorPickFolder();
    void customEditorPickInstaller();
    void runSetupInstaller(const std::filesystem::path& installer, const std::filesystem::path& target_dir);
    void addFolder(const std::filesystem::path& folder);
    std::shared_ptr<std::atomic_uint32_t> custom_token_ = std::make_shared<std::atomic_uint32_t>(0);
    custom_game_ui::State custom_editor_;
    // The editor's poster: the name it was asked for, when to ask (debounce; 0: nothing pending),
    // the request generation (a newer one discards older answers) and the image shown.
    std::wstring custom_poster_name_;
    uint64_t custom_poster_at_ = 0;
    uint64_t custom_poster_generation_ = 0;
    ImageBytes custom_poster_;
    std::array<ImageBytes, 7> props_art_; // Unified Game Properties → Grafika: cover, poster, landscape, hero, logo, disc, box scan previews.
    uint64_t props_art_generation_ = 0;
    // When Artwork Browser / Crop / Identify was launched from Game Properties, closing it returns here.
    std::optional<Game> props_return_game_;
    // Wersje: the way picked in W co gramy?, for the launch it leads to; the one starting now.
    struct LaunchSetChoice { std::string key; int index = -1; };
    LaunchSetChoice launch_set_choice_, launch_set_now_;
    custom_game_ui::Tab props_return_tab_ = custom_game_ui::Tab::general;
    // Tests: answers a poster request at once instead of the artwork lookup (SteamGridDB, Steam store).
    std::function<std::vector<uint8_t>(const Game& game, bool own)> custom_poster_fetch_;
    file_browser::State file_browser_;
    std::function<void(const std::filesystem::path&)> file_browser_done_;
    uint64_t file_browser_preview_at_ = 0; // GetTickCount64() when the highlighted image is read; 0 = none.
    std::filesystem::path file_browser_preview_path_;
    std::vector<bool> file_browser_thumbs_; // Per entry: its small picture was asked for.
    bool file_browser_thumbs_busy_ = false;
    uint32_t file_browser_generation_ = 0;  // The folder shown; late pictures of another are dropped.
    settings_ui::ColorEditor color_editor_;
    // Injectable so UI tests never show a modal Windows dialog.
    std::function<std::filesystem::path(HWND, bool folder, const std::filesystem::path& initial)> pick_path_; // Tests only.
    // DRM-free folders: the catalog (drm-free.json), its library games and the one scan at a time.
    apps::Choice app_choice_;             // Aplikacje: the player's answers and own entries (apps.json).
    std::vector<apps::Found> apps_found_; // On this computer, from the last look.
    std::set<std::string> apps_missing_;  // Added ones whose file is gone.
    bool apps_known_ = false, apps_looking_ = false;
    uint64_t apps_generation_ = 0;
    drm_free::Catalog drm_catalog_;
    std::vector<Game> drm_library_;
    std::shared_ptr<std::atomic_bool> drm_stop_;     // Interrupts the running scan (keeps its partial result).
    uint32_t drm_generation_ = 0;                     // The running scan; older messages are ignored.
    bool drm_scanning_ = false, drm_identifying_ = false, drm_idle_scan_ = false;
    bool drm_pending_ = false, drm_pending_full_ = false, drm_started_ = false;
    drm_free::Progress drm_progress_;
    ULONGLONG drm_next_idle_ = 0;
    // The folders' own times, looked at when the player comes back to Launchme: a game put there meanwhile is found at once.
    std::vector<int64_t> drm_stamp_;
    ULONGLONG drm_look_at_ = 0, drm_looked_at_ = 0; // The look asked for (0: none), and the last one.
    bool drm_looking_ = false, drm_again_ = false, drm_manual_ = false; // drm_manual_: the running scan answers the player, also when nothing is new.
    size_t drm_added_ = 0;                          // Games the running scan has added so far.
    std::string drm_confirm_; // Folder row waiting for its second "Usuń".
    // Injectable so UI tests never show a modal Windows dialog.
    std::function<std::filesystem::path(HWND)> pick_games_folder_; // Tests only.
    std::function<std::filesystem::path(HWND, const std::filesystem::path&)> pick_sound_folder_; // Tests only.
    void pickMusicFile(); // Motyw muzyczny → Własny plik… (settings.cpp).
    void applyUiSounds(); // Dźwięki interfejsu's set, switches, volume and mute into audio_ (music.cpp).
    std::vector<std::wstring> sound_files_; // Audio files of settings_.sound_folder, as listed in Settings → Dźwięk.
    std::vector<std::wstring> ui_sound_packs_; // Custom sets (<config>/sounds) after the built-in ones in Zestaw dźwięków.
    // Motywy AudioLoadera (sound_themes.cpp): the list as far as it was read, and the theme being downloaded.
    struct SoundThemes {
        std::vector<audioloader::Theme> list;
        int next = 1;          // The page to read; 0: all of it is here.
        bool loading = false, failed = false;
        std::string installing; // A theme's id.
    } sound_themes_;
    audioloader::Get sound_themes_get_ = [](const std::wstring& url, size_t limit) { return httpGet(url, L"", limit); };
    void soundThemeRows();
    void loadSoundThemes();
    bool soundThemeActivate(const settings_ui::Row& row);
    void useSoundPack(const std::wstring& name); // Chosen and heard at once.
    // The plugin shop (Sklepy → Pluginy; src/app/plugin_catalogue.cpp) and what plugins ask to have fetched (src/app/plugin_requests.cpp).
    struct PluginCatalogue {
        std::vector<plugins::catalogue::Entry> list;
        bool loading = false, failed = false, read = false;
        std::string installing;  // Being downloaded or installed.
        std::string switch_on;   // Installed from here for the first time: on at once.
        enum class View { all, installed, updates } view = View::all;
        std::wstring query;
        uint64_t query_at = 0;   // The typed text is applied when it rests until this time.
        uint64_t read_at = 0;    // GetTickCount64 of the list.
        std::string page;        // The plugin whose own page was opened from the shop: Back returns there.
        bool from_settings = false;   // Ustawienia → Pluginy opened the shop: Back returns there.
        bool settings_return = false; // The shop opened a plugin's settings: Back returns to the shop.
        std::string confirm_remove;   // "Potwierdź" on this plugin's row.
    } plugin_catalogue_;
    struct PluginInfo { // One plugin, from the catalogue, the installed ones and those that came with Launchme.
        std::string id, version, license, homepage, image;
        std::wstring name, about, author;
        std::vector<std::string> languages, network;
        std::vector<plugins::catalogue::Credit> credits;
        uint64_t size = 0;
        const plugins::catalogue::Entry* offer = nullptr;
        const plugins::Plugin* here = nullptr;
        bool shipped = false, newer = false, busy = false; // shipped: not installed, and its package is here.
    };
    std::optional<PluginInfo> pluginInfo(const std::string& id) const;
    std::vector<PluginInfo> pluginInfos() const;
    int pluginUpdates() const;
    void pluginsChanged();
    plugin_ui::Page pluginShopPage() const;
    void showPluginShop(bool refreshed);
    void openPluginShop(bool from_settings = false);
    void pluginShopCommand(const std::string& command, const std::wstring* query);
    void pluginShopAccept(const plugin_ui::Row& row);
    bool pluginShopBack();
    bool pluginOfferOpen() const;
    void openPluginOffer(const std::string& id);
    std::optional<recomp::App> pluginOfferApp(const std::string& page) const;
    void composePluginOffer();
    void pluginOfferAct(recomps_ui::Act act, int index);
    void installPluginZip();
    void pluginListRows();
    bool pluginRemoveRow(const std::string& id);
    // UI tests never ask the network: empty, the list is "not available".
    std::function<HttpResponse(const std::wstring&, size_t)> plugin_catalogue_get_;
    plugins::catalogue::Fetch plugin_catalogue_fetch_;
    plugins::host_requests::Transport plugin_transport_ = pluginTransport();
    static plugins::host_requests::Transport pluginTransport();
    std::shared_ptr<std::atomic_bool> plugin_requests_cancel_;
    // What the plugins have for the player's games: badges, a line on the game's page, notifications (plugin_badges.cpp).
    struct PluginBadgesState {
        struct Asked { uint64_t at = 0; size_t mark = 0; uint32_t generation = 0; };
        std::map<std::string, plugins::badges::Known> known; // By the plugin's ID; kept in plugins/badges.json.
        std::map<std::string, Asked> asked;
        uint32_t generation = 0;
        bool loaded = false;
    } plugin_badges_;
    struct PluginBadge { std::string plugin; const plugins::badges::Badge* badge; };
    struct DetailTip { std::wstring title, text; std::string plugin; bool empty() const { return text.empty(); } }; // plugin: empty for the mods.
    void loadPluginBadges();
    void refreshPluginBadges(bool force = false);
    // The plugins' lists as collections of the library (SDK 4), and the games of each; none for a child's profile.
    std::vector<SteamCollection> pluginCollections() const;
    void pluginCollectionMembers();
    wchar_t pluginCollectionGlyph(const std::string& id) const;      // 0: not a plugin's list, or without an icon of its own.
    std::wstring pluginCollectionOwner(const std::string& id) const; // The plugin's name; empty: not a plugin's list.
    void receivePluginBadges(plugins::Result& message);
    std::vector<PluginBadge> pluginBadges(const Game& game) const;
    DetailTip detailTip(const Game& game) const;
    std::vector<PluginBadge> pluginPills(const Game& game) const; // Its badges that are buttons on Szczegóły.
    void openPluginBadge(const Game& game, const std::string& plugin); // The plugin's own command for the game.
    std::vector<ViewContext::PluginPill> detail_pills_; // As last drawn.
    std::array<float, details_layout::max_pills> detail_pill_expand_{};
    const plugins::catalogue::Entry* pluginOffer(const std::string& id) const;
    void loadPluginCatalogue();
    bool pluginCatalogueActivate(const settings_ui::Row& row);
    void installPluginOffer(const std::string& id);
    void dropPluginCommand(); // Its answer is not wanted any more: the page was left.
    void performPluginRequests(plugins::Result& message);
    void pluginWaiting(std::optional<std::wstring> status); // On the plugin's page while its requests are fetched; nothing: over.
    std::optional<std::wstring> plugin_page_status_;        // The page's own, meanwhile.
    void pluginOfferInstalled(const plugins::Result& message);
    void pluginModDone(const plugins::Result& message);
    std::function<std::filesystem::path(HWND)> pick_image_; // Tests only ("Zmień grafikę → Z dysku…").
    std::vector<Game> shortcut_library_, nested_games_;
    std::unordered_map<std::wstring, std::vector<Game>> platform_games_;
    // Wydawcy and Developerzy: each studio's game keys (most games first) and its games by its key
    // (L"publisher:capcom").
    std::array<std::vector<studios::Entry>, studios::role_count> studio_groups_;
    std::unordered_map<std::wstring, std::vector<Game>> studio_games_;
    std::string studio_board_return_;            // The board a studio's library was opened from (Back returns there).
    std::wstring nested_platform_;
    std::vector<SteamCollection> collections_source_, settings_collections_;
    std::unordered_set<uint32_t> excluded_ids_;
    // Asks the Steam worker for a fresh snapshot of the same account (LibraryMessage::refresh).
    // Otherwise the worker sleeps until Steam's files or registry really change.
    std::shared_ptr<WakeSignal> steam_rescan_ = std::make_shared<WakeSignal>();
    // Silent low-priority Steam ownership re-check (e.g. window focus return) without spinning the refresh icon.
    std::shared_ptr<std::atomic_bool> steam_owned_check_ = std::make_shared<std::atomic_bool>(false);
    // Wakes the PC store watcher (shutdown); it rescans only after a store's data changed.
    std::shared_ptr<WakeSignal> pc_watch_wake_ = std::make_shared<WakeSignal>();
    static constexpr size_t search_most = 500; // Games listed; a letter alone finds most of a library.
    std::vector<Game> search_results_;
    std::vector<Game> search_library_; // With the apps in it; empty: grouped_library_ is what is searched.
    bool search_library_ready_ = false;
    size_t search_total_ = 0;
    std::unordered_map<std::string, game_index::Reason> search_reasons_;
    std::unordered_set<std::string> search_similar_;
    mutable title_finder::Titles folded_titles_; // Of the list searched last.
    mutable uint64_t titles_used_ = 0;
    std::wstring search_shown_query_; // The query search_results_ answer: another one starts from the top.
    std::vector<std::wstring> category_titles_;
    Category private_category_; // Title follows the language in buildShelves().
    LruCache<CachedArt, CachedArtBytes> art_{art_budget};
    // The TV grid's look-ahead (dropPassedArt): the games of the screens around the last one, and how it moves.
    std::unordered_set<std::string> grid_asked_;
    size_t grid_first_ = 0;
    std::chrono::steady_clock::time_point grid_moved_{};
    bool grid_back_ = false, grid_fast_ = false;
    void dropPassedArt(size_t first, size_t end);
    std::vector<uint32_t> used_cards_; // Renderer::usedCards' answer, its room kept between looks.
    std::vector<GameCard> cards_;
    Audio audio_;
    VolumeMonitor volume_monitor_;
    ControllerInput controller_input_;
    // The pad and headset censuses sleep until a device change (or their slow battery refresh).
    std::shared_ptr<WakeSignal> controller_rescan_ = std::make_shared<WakeSignal>();
    std::shared_ptr<WakeSignal> headphones_rescan_ = std::make_shared<WakeSignal>();
    std::function<std::vector<devices::Controller>()> read_controllers_ = enumerateControllers;
    std::function<std::optional<headphones::State>()> read_headphones_ = [] { SystemAudio audio; return audio.headphonesState(); };
    bool headphones_connected_ = false, headphone_image_requested_ = false, headphone_image_ready_ = false;
    std::vector<devices::Controller> connected_pads_;
    size_t connected_controllers_ = 0;
    bool couch_category_pending_ = false;
    std::wstring controller_id_;
    std::wstring controller_name_;
    std::unique_ptr<DeviceService> device_service_;
    device_ui::State device_state_;
    ScreenMode device_return_ = ScreenMode::shelves;
    devices::Panel bluetooth_return_ = devices::Panel::controllers;
    bool bluetooth_from_panel_ = false; // Bluetooth opened from another device panel (Back returns there).
    ULONGLONG next_panel_poll_ = 0;
    // Settings → Dźwięk / Kontrolery: the panel the service shows for them, its latest data and
    // whether one snapshot of that panel arrived; a pending system volume command (its sequence).
    std::optional<devices::Panel> settings_device_panel_;
    devices::Snapshot settings_devices_;
    bool settings_devices_ready_ = false;
    ULONGLONG settings_device_poll_ = 0;
    std::array<uint64_t, 2> settings_volume_pending_{}; // Output, input.
    int audio_drag_column_ = -1;
    uint64_t audio_command_sequence_ = 0;
    std::unordered_set<int> controller_images_;
    std::unordered_set<int> controller_image_requests_;
    Renderer renderer_;
#ifdef LAUNCHME_UI_TEST
    // LAUNCHME_UI_SETTLE=1: every motion comes to its end before a test takes a picture.
    const bool settles_ = std::getenv("LAUNCHME_UI_SETTLE") && (renderer_.before_capture = [this] {
        for (int i = 0; i < 40; ++i) { last_frame_ -= std::chrono::milliseconds(50); tick(); }
    }, true);
#endif
    FrameProfiler profiler_;
    int refresh_hz_ = 0, target_hz_ = 60;
    bool paint_deferred_ = false, frame_painting_ = false, size_move_ = false; // deferPaint()/updateFrame().
    ULONGLONG last_tick_ms_ = 0;
    std::deque<Notification> notifications_;
    std::optional<VolumeNotice> volume_notice_;
    size_t selected_ = 0;
    size_t category_ = 0;
    std::vector<Game> xmb_top_;    // XMB top row: recent games, all, collections, PC stores, consoles, settings.
    std::vector<Game> xmb_recent_games_; // Ostatnio grane's column when shown as one clock tile (xmb_recent_icon).
    size_t xmb_column_ = 0;        // Focused top-row tile.
    int xmb_row_ = -1;             // -1 = the tile itself, otherwise a game in its column.
    std::unordered_map<std::string, int> xmb_rows_; // Remembered column position per xmbKey.
    std::unordered_map<int, std::vector<Game>> xmb_pc_columns_; // A PC platform's column (GameSource), buildXmbPcColumns.
    // Identity of every XMB card (top tile or column game) and Renderer::slotGeneration() after
    // the last rebuildXmb, as flix_slots_: a rebuild over the same list keeps unchanged tiles.
    std::vector<std::string> xmb_card_keys_;
    uint64_t xmb_slots_ = ~uint64_t{0};
    // The same for the default shelves: the shelf's category id and its cards' identities.
    std::string shelf_cards_category_;
    library_view::Options shelf_cards_presentation_; // The library view the kept cards were bound for.
    std::vector<std::string> shelf_card_keys_;
    uint64_t shelf_slots_ = ~uint64_t{0};
    ScreenMode screen_ = ScreenMode::shelves;
    float grid_scroll_ = 0;
    // Siatka's collection tiles: the focused one (-1: the games have the focus), the last one, the pointer's,
    // the row's sideways slide (eased towards its target) and the collection opened from them (Back returns).
    int band_focus_ = -1, band_last_ = 0, band_hover_ = -1;
    // Siatka's collection tiles ride on the games' scroll as the game tiles do: eased towards grid_scroll_
    // at the cards' own rate, so the band and the rows below it move together instead of the band jumping.
    float band_scroll_ = 0;
    float band_slide_ = 0, band_slide_target_ = 0;
    std::string band_return_;
    // Katalog's list (src/app/library_catalog.cpp): its focus (-1: the games have it), when the entry under it opens,
    // its scroll, and the entries kept while what they read is the same.
    struct CatalogState {
        int focus = -1, hover = -1, shown = -1;
        uint64_t open_at = 0;
        float scroll = 0, scroll_target = 0;
        bool settled = false, wheeled = false;
        mutable std::vector<catalog_layout::Entry> entries;
        mutable std::vector<uint64_t> key;
        mutable uint64_t built = 0;
    } catalog_;
    std::wstring search_query_;
    size_t search_after_ = 0; // Characters after the search field's insertion point.
    size_t searchCaret() const { return search_query_.size() - std::min(search_after_, search_query_.size()); }
    bool search_dirty_ = false;
    std::vector<std::wstring> recent_searches_;
    bool recent_searches_loaded_ = false;
    int recent_search_focus_ = -1; // Row of recent_searches_ under the empty field; -1: none.
    bool clear_history_confirm_ = false;
    size_t forget_search_ = 0;     // PromptKind::forget_search: the row asked about.
    std::chrono::steady_clock::time_point search_edited_{};
    std::vector<settings_ui::Row> settings_rows_;
    std::string settings_rows_page_; // settingsPage() of settings_rows_.
    settings_ui::State settings_state_;
    bool settings_dirty_ = false;
    bool settings_save_failed_ = false;
    bool settings_dragging_ = false;
    settings_ui::LayoutPreview settings_preview_;
    int settings_hover_row_ = -1;
    int settings_hover_badge_ = -1; // The row whose badge button (Row::reset) the pointer is over.
    using TourState = launcher_state::TourState; // tour_state.hpp
    TourState tour_;
    std::chrono::steady_clock::time_point settings_edited_{};
    bool settingsNeedsConfirm(const settings_ui::Row& row) const;
    bool settingsRemoves(const settings_ui::Row& row) const; // Row::removes.
    std::optional<settings_ui::Id> settings_confirm_id_;
    std::string settings_confirm_key_;
    std::wstring settings_secret_input_;
    size_t settings_secret_caret_ = 0;
    bool settings_secret_selected_ = false;
    bool settings_secret_cancel_ = false; // The key/text dialog's Cancel has the focus (Left), else Save.
    bool settings_secret_browse_ = false; // Import-path dialog: Browse, before Cancel and Save.
    launcher_state::GameChanges changes_; // "Co ta gra ma inaczej" of the panel's game, and the set copied from one.
    // The innermost page was opened from outside Settings (a game's "Proton / Wine…"): Back from it
    // leaves Settings instead of showing the page's parent.
    bool settings_page_exits_ = false;
#ifndef _WIN32
    // Ustawienia → Proton i Wine (compat_workers.cpp): what workers found and are doing.
    using CompatSettings = launcher_state::CompatSettings; // compat_state.hpp
    CompatSettings compat_;
    // A Steam game's own Proton page (steam_game.cpp).
    launcher_state::SteamGameSettings steam_game_;
    // "Proton i zmienne" of the panel's game (game_variables.cpp).
    struct GameVariables {
        std::string text, opened_text, tool, opened_tool; // Steam's: as the panel has them now and as they were.
        bool loaded = false;
        std::vector<std::pair<std::string, std::wstring>> tools; // The versions: id, name.
        std::vector<std::string> cards;                          // launch_variables::Card::id by row.
        std::map<std::string, std::string> kept;                 // A value of the user's own while its switch is off.
        bool programs_known = false;
        std::set<std::string> programs; // The wrappers this system has.
    } vars_;
#ifdef __APPLE__
    bool vars_proton_ = false; // Which set of variables: Proton's, or Wine's on a Mac. Tests show either.
#else
    bool vars_proton_ = true;
#endif
    void steamGameLoad();
    void steamGameRows();
    bool steamGameActivate(const settings_ui::Row& row);
    void steamGameApply(steam_game_config::Pending change);
    // A Steam game's mods changed: its WINEDLLOVERRIDES in Steam's launch options (Linux).
    void steamGameOverrides(const Game& game, const std::string& want, const std::string& drop);
    void steamGameAnswer(int index); // PromptKind::steam_game_save.
    using ProtonDbEntry = launcher_state::ProtonDbEntry;
    std::map<std::string, ProtonDbEntry> protondb_;  // By game key, once fetched.
    std::set<std::string> protondb_requested_;
#endif
    // PCGamingWiki technical facts & AreWeAntiCheatYet database (src/app/compat_ratings.cpp).
    std::map<std::string, pcgamingwiki::Facts> pcgw_facts_;
    std::set<std::string> pcgw_requested_;
    std::optional<compat_intel::AntiCheatDb> anticheat_db_;
    bool anticheat_requested_ = false;
    // Emulation BIOS index (src/app/emulation_settings.cpp).
    emulation_bios::Index bios_index_;
    bool bios_scanned_ = false;
    bool bios_scanning_ = false;
    // Sunshine / Apollo & Moonlight streaming state (src/app/settings_actions.cpp, src/app/moonlight_stream.cpp).
    bool sunshine_syncing_ = false;
    std::wstring sunshine_status_;
    MoonlightState moonlight_;
    TranslatorState translator_;
    // itch.io: the library and its installations (src/app/itch.cpp).
    bool itch_syncing_ = false;
    std::wstring itch_status_;
    std::vector<Game> itch_library_;
    std::map<std::string, uint64_t> itch_keys_;              // Game → the account's download key (a paid game's files).
    std::shared_ptr<std::atomic_bool> itch_install_job_;     // The request or installation under way; false: cancelled.
    std::function<itch::InstallOperations()> itch_operations_; // Tests: no network.
    AppSettings settings_;
    LibraryState library_state_;
    std::unique_ptr<LibraryStateWriter> library_writer_;
    library_ui::State library_controls_;
    float library_menu_progress_ = 0, library_views_progress_ = 0; // Filter menu, view drawer.
    float library_dropdown_progress_ = 0; // Independent selector reveal; reversible on a quick close/reopen.
    library_ui::Panel library_panel_shown_ = library_ui::Panel::none; // Last open panel, kept while it fades out.
    // Library search field: typed text is applied a moment later (like the search screen).
    bool library_query_dirty_ = false;
    std::chrono::steady_clock::time_point library_query_edited_{};
    float library_search_progress_ = 0; // The field unfolding under the title.
    // Quick scrolling: when the current run of vertical moves began, the last move, overlay opacity.
    std::chrono::steady_clock::time_point fast_scroll_started_{}, fast_scroll_at_{};
    float fast_scroll_alpha_ = 0;
