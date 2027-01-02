// Private methods and helper types of Launcher, part 1 (included inside class Launcher).
private:
    // Worker queues (app/launcher_queues.hpp).
    using Job = launcher_queues::Job;
    using JobQueue = launcher_queues::JobQueue;
    using StoreRequest = launcher_queues::StoreRequest;
    using StoreQueue = launcher_queues::StoreQueue;
    using MusicQueue = launcher_queues::MusicQueue;
    using TrackedGame = launcher_queues::TrackedGame;
    using GameActivityQueue = launcher_queues::GameActivityQueue;
    using RunningScanQueue = launcher_queues::RunningScanQueue;
    using ArtworkBrowserJob = launcher_queues::ArtworkBrowserJob;
    using ArtworkBrowserQueue = launcher_queues::ArtworkBrowserQueue;
    using AchievementsJob = launcher_queues::AchievementsJob;
    using AchievementsQueue = launcher_queues::AchievementsQueue;
    using DashboardQueue = launcher_queues::DashboardQueue;
    using ScreensaverRequest = launcher_queues::ScreensaverRequest;
    using ScreensaverQueue = launcher_queues::ScreensaverQueue;
    using SteamSyncQueue = launcher_queues::SteamSyncQueue;
    using EsdeWatch = launcher_queues::EsdeWatch;
    // Towarzyszka (app/companion_state.hpp; her code: src/app/companion*.cpp).
    CompanionState companion_;
    // Phone access (companion_remote.cpp): the server, this computer's addresses and its public one.
    std::unique_ptr<remote::Server> remote_;
    std::vector<remote::Address> remote_addresses_;
    std::wstring remote_public_;
    bool remote_failed_ = false; // The port was taken.
    bool remote_loopback_ = false; // UI tests: 127.0.0.1 only, no public-address lookup.
    // Glance (src/app/glance.cpp) and its in-app browser.
    std::unique_ptr<BrowserWindow> browser_;
    std::function<void(const std::wstring&)> browse_; // Offline UI tests capture the action.
    glance_ui::State glance_;
    bool glance_hover_ = false, glance_busy_ = false, glance_pending_ = false;
    bool glance_pending_refresh_ = false;
    std::shared_ptr<std::atomic_int> glance_image_focus_ = std::make_shared<std::atomic_int>(0);
    Spring glance_hover_motion_;
    float glance_shortcut_progress_ = 1;
    std::vector<glance::OwnedGame> glance_roster_;
    uint32_t glance_generation_ = 0;
    ULONGLONG glance_requested_ = 0;
    std::string glance_chip_;              // Asked for; Feed::chip is what came.
    bool glance_chip_only_ = false;        // A chip of the page just read: nothing to download but pictures.
    std::shared_ptr<std::atomic_bool> glance_cancel_ = std::make_shared<std::atomic_bool>(false);
    uint64_t glance_prefetch_at_ = 0;
    std::shared_ptr<std::atomic_bool> glance_prefetch_busy_ = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> glance_prefetch_cancel_ = std::make_shared<std::atomic_bool>(false);
    // Injectable transport; the UI and parser tests never contact real providers.
    glance::Get glance_get_ = httpGet;
    big_box::State big_box_;        // How Big Box's box is turned.
    std::string case_extras_key_;   // The game whose back and manual were asked for last.
    uint32_t case_extras_generation_ = 0;
    std::string case_scans_done_;   // The game whose scans have been looked for: they are with the renderer, or there are none.
    CaseArtShelf case_art_;         // Boxes looked at and their neighbours (caseArtId).
    uint32_t case_art_epoch_ = 0;   // Moved on by forgetCaseArt(): what was being read then is not kept.
    std::shared_ptr<std::atomic<uint32_t>> case_prefetch_turn_ = std::make_shared<std::atomic<uint32_t>>(0);
    std::unordered_map<std::string, std::filesystem::path> case_manuals_; // Game key -> its manual (a PDF).
    manual_ui::State manual_;       // Instrukcja.
    bool menu_manual_ = false;      // The open game menu's game has one.
    std::set<int> manual_pending_;  // Pages asked of the worker.
    // Tests: pages drawn at once, without the system's PDF engine.
    std::function<pdf_pages::Page(const std::filesystem::path&, int, uint32_t)> manual_render_;
    // Profil (src/app/profile.cpp): the page, its pictures (the player's, game covers, achievement
    // icons), the background read in flight, and the journal and achievement history it shows.
    profile_ui::State profile_;
    struct ProfileSlot {
        enum class Kind { avatar, cover, icon } kind = Kind::cover;
        std::string key;  // cover: the game.
        std::wstring url; // icon: the achievement's picture.
    };
    // Podsumowanie (src/app/recap.cpp), over the profile.
    recap_ui::State recap_;
    std::vector<play_recap::Period> recap_periods_; // By recap_.choices.
    std::unordered_set<std::string> recap_shown_;   // The games that may appear in it.
    struct RecapImage { std::string key; bool upright = false; std::wstring icon = {}; }; // icon: an achievement's, instead of the game's.
    std::map<std::wstring, ImageBytes> recap_icons_;
    std::vector<RecapImage> recap_images_;          // Renderer::setRecapImage indices.
    struct FilmQueue;                               // Frames on their way to the file (recap.cpp).
    std::shared_ptr<FilmQueue> recap_film_;
    int recap_film_next_ = 0, recap_film_count_ = 0;
    void recapSave();
    void recapFilmPainted();
    void recapFilmStop();
    void openRecap();
    void closeRecap();
    void buildRecap();
    void bindRecapArt();
    void rebuildRecap();                            // New achievements came in: the same moment of the new film.
    void recapArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image);
    bool tickRecap(float dt);
    void recapStep(int amount);
    void recapChoose(int choice);
    void recapPause();
    void recapKey(WPARAM key, bool repeated);
    void recapClick(float x, float y);
    const Game* recapGame(const std::string& key) const;
    std::vector<ProfileSlot> profile_slots_; // Renderer::setProfileImage indices.
    std::vector<uint8_t> profile_avatar_;
    std::map<std::wstring, std::vector<uint8_t>> profile_icons_;
    uint32_t profile_generation_ = 0;
    aurelia_ui::State aurelia_ui_;
    // Tryb TV: its entrance and exit (0 hidden … 1 shown) and its last state, drawn while it fades away.
    float aurelia_motion_ = 0;
    aurelia_ui::State aurelia_closing_;
    aurelia::Transport aurelia_transport_;
    aurelia::InstallationInfo aurelia_installation_;
    std::function<aurelia::Reply(const aurelia::Release&, const aurelia::Cancel&, const std::function<void(uint64_t, uint64_t)>&)> aurelia_installer_;
    SteamHttp aurelia_get_;
    std::shared_ptr<std::atomic_uint32_t> aurelia_epoch_ = std::make_shared<std::atomic_uint32_t>(0);
    // The drawer's conversation: its listener's cancel flag, its generation (a late reply of a
    // closed or other conversation is dropped) and the drafts of this account's session.
    friend_chat::State friend_chat_;
    std::shared_ptr<std::atomic_bool> friend_chat_cancel_ = std::make_shared<std::atomic_bool>(false);
    uint32_t friend_chat_generation_ = 0;
    std::map<uint64_t, std::wstring> friend_chat_drafts_;
    bool aurelia_active_ = false, aurelia_authenticated_ = false, aurelia_helper_busy_ = false, aurelia_download_poll_ = false;
    // Aurelia's list is the Steam library only without a local Steam client (initializeAurelia);
    // otherwise its worker only follows the session, woken by its own signal.
    bool aurelia_library_source_ = false;
    bool aurelia_steam_client_ = false; // A Steam client with a signed-in account here (at start).
    std::shared_ptr<WakeSignal> aurelia_rescan_ = std::make_shared<WakeSignal>();
    void aureliaRescan() { steam_rescan_->wake(); aurelia_rescan_->wake(); }
    uint64_t aurelia_account_ = 0, aurelia_poll_at_ = 0, aurelia_cloud_at_ = 0;
    uint32_t aurelia_page_generation_ = 0;
    std::wstring aurelia_account_name_, aurelia_version_, aurelia_setup_status_;
    bool aurelia_version_told_ = false; // aureliaVersionNotice: once a run.
    void aureliaVersionNotice();
    std::map<uint32_t, aurelia::Cloud> aurelia_cloud_;
    std::map<uint32_t, aurelia::Download> aurelia_downloads_;
    std::set<uint32_t> aurelia_operations_;
    std::set<uint32_t> aurelia_playing_;
    std::map<uint32_t, uint64_t> aurelia_stopping_; // Zamknij grę through Aurelia: the deadline (0 while asked).
    uint64_t aurelia_catch_up_at_ = 0;
    bool aurelia_catch_up_busy_ = false;
    std::unordered_set<std::string> aurelia_caught_up_; // Pending uploads tried in this run.
    // macOS: the Windows Steam client in Wine that runs Windows builds (the setup page).
    aurelia::SteamWine aurelia_steam_wine_;
    bool aurelia_steam_wine_busy_ = false;
    bool aurelia_stand_in_busy_ = false; // aureliaworks is being downloaded or switched.
    // macOS: what each installed game was built for (library/mac_build.hpp), read once per installation in the
    // background (src/app/mac_builds.cpp). macBuildFor answers `unknown` until then; the cards carry it for drawing.
    struct KnownMacBuild { std::wstring place; MacBuild build = MacBuild::unknown; bool ready = false; };
    std::unordered_map<std::string, KnownMacBuild> mac_builds_;
    std::vector<Game> mac_build_queue_;
    bool mac_build_busy_ = false;
    MacBuild macBuildFor(const Game& game) const;
    void stampMacBuilds();   // The cards just built: known answers at once, the rest asked for.
    void readMacBuilds();
    static std::wstring macBuildLabel(MacBuild build); // "Natywna · Apple Silicon"; empty: unknown.
    bool steam_patch_busy_ = false; // A patch's package is being downloaded or opened.
    void aureliaWindowsRows(); // The page "Gry Windows ze Steam" (src/app/steam_patch.cpp).
    void steamPatchOpen(bool undo);
    void aureliaSteamWineCheck();
    void aureliaSteamWine(aurelia_ui::Action action);
    void aureliaStandInRow();      // aureliaworks (experimental): its switch, on the setup page or macOS's page of Windows games.
    void aureliaStandIn();
    void aureliaWindowsBuildsRow();
    static std::wstring signInName();
    json::Value aurelia_page_data_;
    aurelia_ui::Action aurelia_library_action_ = aurelia_ui::Action::install;
    const wchar_t* aureliaLibraryTitle() const;
    void aureliaReportDuplicates();
    void initializeAurelia();
    void startAureliaLibraryWorker();
    void toggleAurelia();
    void installAurelia();
    void aureliaRows();
    void aureliaPage(aurelia_ui::Page page);
    void aureliaActivate(aurelia_ui::Row row, bool confirmed = false);
    void aureliaSubmit();
    // The in-app sign-in page (Steam's QR code and the account's name and password together, Steam
    // Guard by stdin): one `login` runs at a time; its stdin and cancel flag, and its generation (a
    // later one drops the earlier's replies).
    void aureliaOpenSignIn();
    void aureliaLoginProcess(aurelia::Request request);
    void aureliaStopLoginProcess();
    void aureliaCancelLogin();
    bool aurelia_session_known_ = false; // Aurelia answered whether the session is signed in.
    std::shared_ptr<aurelia::Input> aurelia_login_input_;
    std::shared_ptr<std::atomic_bool> aurelia_login_cancel_;
    uint32_t aurelia_login_generation_ = 0;
    // Steam Family Sharing: the games the account borrows (Aurelia's list), added to the Steam library.
    std::vector<Game> aurelia_family_;
    void mergeAureliaFamily(LibraryMessage& library) const;
    void aureliaRequest(aurelia::Request request, std::function<void(Launcher&, aurelia::Reply)> done,
                       std::function<void(Launcher&, json::Value)> progress = {}, std::shared_ptr<std::atomic_bool> cancel = {});
    void aureliaOperation(aurelia::Request request, const Game& game);
    void aureliaLaunch(const Game& game, uint64_t join_friend = 0, uint64_t lobby = 0); // Both: into that friend's lobby.
    void aureliaStop(const Game& game);
    void aureliaUninstall(const Game& game);
    void aureliaCover();
    void aureliaAnswer(bool yes);
    void aureliaBrowseLibrary();
    bool aureliaManaged(const Game& game) const;      // Installed, launched and removed through Aurelia.
    bool aureliaCloudEnabled() const;
    bool aureliaCloudFor(const Game& game) const;     // Its cloud state is checked and shown.
    int aureliaVisibleRows() const;
    void aureliaPoll(uint64_t now);
    void aureliaApplyDownloads(const json::Value& data);
    void aureliaSyncInstallations(const std::set<uint32_t>& released = {});
    void aureliaCheckCloud(const Game& game, bool force = false);
    std::wstring aureliaCloudText(const Game& game) const;
    // A game switched to Aurelia by hand (its launch options, its Aurelia page): its cloud saves synced
    // at once (aurelia.cpp); a conflict or failure opens its cloud page.
    void aureliaManagedNow(const Game& game);
    void aureliaCloudFailed(const Game& game, const std::wstring& title, const std::wstring& reason);
    // Its saves synced now (both ways, or up alone), told in notifications; a failure as above.
    void aureliaCloudSync(const Game& game, bool upload);
    // Standalone sessions Launchme did not see end (AppSettings::aurelia_cloud_pending): their saves go up
    // once Aurelia no longer runs the game, asked every minute, once per game in a run.
    void aureliaCloudCatchUp(uint64_t now);
    void aureliaCloudSettled(uint32_t app); // Its saves are in the cloud: nothing pending.
    // Opcje uruchamiania → Zapisuj log Aurelii: a new log in the game's aurelia/ log folder for one of its
    // commands, its first line saying what for; empty when the switch is off.
    std::filesystem::path aureliaLog(const Game& game, std::wstring_view what);
    std::shared_ptr<std::atomic_bool> profile_cancel_ = std::make_shared<std::atomic_bool>(false);
    // Czy to u mnie zadziała (src/app/hardware_check.cpp): the desktop pane's check of a PC game's
    // requirements against this PC. Read on a worker once per game; UI tests answer it themselves.
    struct HardwareData { sysreq::Requirements needs; HardwareProfile machine; };
    struct HardwareAsk { std::string key; uint32_t app_id = 0; std::string gog_id; };
    using HardwareReader = std::function<HardwareData(const HardwareAsk&)>;
    struct HardwareEntry { sysreq::Requirements needs; sysreq::Verdict verdict; std::optional<bool> assessed_installed; };
    HardwareReader hardware_reader_;
    std::map<std::string, HardwareEntry> hardware_;
    std::set<std::string> hardware_asked_;
    sysreq::Machine hardware_machine_;
    bool desktop_hardware_open_ = false;
    void hardwareView(const Game& game, desktop_ui::Hardware& view);
    void hardwareArrived(const std::string& key, HardwareData data);
    ProfileReader profile_reader_; // UI tests answer it; empty: readProfile on a worker (the running launcher only).
    play_journal::Journal journal_;
    past_games::Records past_games_;
    bool past_games_loaded_ = false;
    std::vector<Game> profile_past_; // Those the open profile shows, in its order.
    bool journal_loaded_ = false, journal_dirty_ = false;
    bool journal_readable_ = true; // false: play-journal.tsv was there but unreadable at load (profile.cpp).
    uint64_t next_journal_save_ = 0;
    achievement_history::History history_;
    bool history_loaded_ = false;
    void loadProfileData();
    void journalPlayed(const std::string& key, const std::wstring& name, uint64_t ms);
    void journalLaunched(const std::string& key, const std::wstring& name);
    void saveJournal();
    void recordAchievements(const std::string& key, const std::wstring& name, const SteamAchievements& list);
    // Launchme's lasting copy of earned achievements (src/app/earned_achievements.cpp).
    std::string earnedGame(const Game& game) const;
    std::string earnedAccount(const Game& game) const;
    void openEarnedAchievements();
    // A list just read: the copy learns from it and gives back what the store forgot; how many.
    // `key`: gameKey; `game`: the copy's key for it.
    uint32_t keepEarned(const std::string& key, const std::string& game, const std::string& account, SteamAchievements& list);
    uint32_t keepEarned(const Game& game, SteamAchievements& list);
    void tickEarnedAchievements();
    void earnedSessionEnded(const Game& game);
    void showKeptAchievements(bool on);
    uint64_t earned_looked_ = 0; // The Steam account whose files were looked at since the start.
    void rebuildProfile();
    void bindProfileArt();
    void profileArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image);
    void startProfileScan(bool steam);
    void profileScanned(uint32_t generation, bool steam, ProfileScanResult result);
    void profileMove(int dx, int dy);
    void profileAccept();
    std::wstring profileName() const;
    mutable std::wstring profile_name_;
    mutable uint64_t profile_name_account_ = 0;
    DrawerDashboard profile_tile_; // The drawer's tile, refreshed every few seconds (profileTile).
    uint64_t profile_tile_at_ = 0;
    void profileTile(DrawerDashboard& tile);
    // Her premiere remarks from Glance's calendar (companion_events.cpp); UI tests read no calendar.
#ifdef LAUNCHME_UI_TEST
    std::function<std::vector<std::wstring>(int)> companion_premieres_ = [](int) { return std::vector<std::wstring>{}; };
#else
    std::function<std::vector<std::wstring>(int)> companion_premieres_ = &Launcher::glancePremieres;
#endif
    bool controller_left_trigger_ = false; // L2/LT held: its press opens and closes her chat.
    // The game index (src/app/game_index.cpp).
    std::shared_ptr<game_index::Service> game_index_;
    bool game_index_dirty_ = false, game_index_filling_ = false;
    std::chrono::steady_clock::time_point game_index_changed_{};
    ULONGLONG game_index_started_ = 0, game_index_later_at_ = 0;
    std::vector<std::string> game_index_later_; // Touched once game_index_later_at_ passes.
    uint64_t game_index_revision_ = 0;
    // Game lengths for the index (game_index.cpp): the HowLongToBeat plugin asked about one owned
    // game at a time, quietly, while nothing else needs it; installed and recently played first.
    void fillGameLengths();
    ULONGLONG length_fill_at_ = 0;
    int length_fill_misses_ = 0;                  // Lookups in a row that found no time: a long pause after a few.
    static constexpr int length_fill_pause_after = 6;
    std::unordered_set<std::string> length_fill_tried_; // This start's attempts.
    std::shared_ptr<std::atomic_bool> game_index_posted_ = std::make_shared<std::atomic_bool>(false);
    // Tests adjust the worker (transports, no background requests).
#ifdef LAUNCHME_UI_TEST
    std::function<void(game_index::ServiceConfig&)> game_index_configure_ = [](game_index::ServiceConfig& config) {
        config.background = false; config.steam_root.clear(); config.steam_stats = {}; config.rawg_key.clear(); // Never this machine's Steam or the network.
    };
#else
    std::function<void(game_index::ServiceConfig&)> game_index_configure_;
#endif
    // Pobierania (src/app/downloads.cpp).
    downloads_ui::State downloads_state_;
    std::vector<Game> downloads_games_;
    std::vector<Game> download_history_; // Installed in this session, the newest first.
    std::chrono::steady_clock::time_point downloads_refreshed_{};
    struct PluginComparison {
        plugins::TimeComparison value;
        std::wstring name;
        std::string locale;
        uint32_t generation = 0;
        uint64_t checked_at = 0;
        bool pending = false;
    };
    struct PluginPlaytime {
        std::optional<uint64_t> seconds, session_started;
        uint64_t session_ms = 0, checked_at = 0;
        bool pending = false;
    };
    std::map<std::string, PluginComparison> plugin_comparisons_;
    std::map<std::string, PluginPlaytime> plugin_playtimes_;
    uint32_t plugin_details_generation_ = 0, plugin_widget_generation_ = 0;
    uint64_t next_plugin_widget_refresh_ = 0;
    std::string plugin_widget_scope_;
    Game plugin_page_game_;
    std::optional<Game> pluginActiveGame() const;
    std::string pluginWidgetScope() const;
    std::optional<plugins::Action> pluginDetailProvider() const;
    int pluginDetailAction() const;
    void openPluginDetail();
    void pollPluginGameViews();
    void requestGameComparisons(const Game& game, bool force = false);
    static std::string pluginComparisonKey(const std::string& plugin, const Game& game);
    const PluginComparison* pluginComparison(const std::string& plugin, const Game& game) const;
    void ensurePluginPlaytime(const Game& game);
    std::optional<uint64_t> pluginPlaytimeSeconds(const Game& game) const;
    json::Value pluginGameParams(const Game& game) const;
    bool receivePluginGameView(const plugins::Result& message);
    std::wstring pluginWidgetText(size_t index) const;
    // Achievements of games outside Steam from a plugin (src/app/plugin_achievements.cpp): the
    // last answer per game key, the list the achievements screen shows and the counts the card,
    // the game index and the previews use. Store requests go through store_gateway_.
    struct PluginAchievements {
        std::string plugin, locale;
        std::wstring name;               // The game's title when asked (a rename asks again).
        SteamAchievements list;          // Empty: none for this game, or not known yet.
        std::wstring source, message;
        uint32_t generation = 0;
        uint64_t checked_at = 0;
        bool pending = false, answered = false;
    };
    std::map<std::string, PluginAchievements> plugin_achievements_;
    // Local achievements of DRM-free games (src/app/local_achievements.cpp):
    // the last list read from its saves per game key. They win over an achievements plugin.
    struct LocalAchievements {
        SteamAchievements list;
        uint32_t app_id = 0;    // The game's Steam AppID; 0 unknown.
        uint64_t checked_at = 0;
        bool pending = false, answered = false, found = false, recomp = false; // found: the folder has local achievements.
    };
    std::map<std::string, LocalAchievements> local_achievements_;
    std::filesystem::path localAchievementsFolder(const Game& game) const; // Empty: not a local game.
    const LocalAchievements* localAchievements(const Game& game) const; // Answered, with local achievements found.
    void requestLocalAchievements(const Game& game, bool force = false);
    void receiveLocalAchievements(std::unique_ptr<AchievementsMessage> message);
    // Recomp Achievements (src/app/recomp_achievements.cpp): RL_SESSION channel, default.xex & ReXGlue .toml.
    std::optional<recomp_achievements::Target> recompAchievementTarget(const Game& game) const;
    void startRecompSession(const Game& game, GameAction& action);
    void stopRecompSession(const std::string& key);
    void endRecompSession(const std::string& key);
    void stopAllRecompSessions();
    void pollRecompSessions(const std::vector<std::pair<std::string, Game>>& running);
    void onRecompSessionResolved(const std::string& key, uint64_t generation, recomp_achievements::Resolved resolved);
    void onRecompChannelMessage(const std::string& key, uint64_t generation, recomp_achievements::Message message);
    void onRecompRexUnlocks(const std::string& key, uint64_t generation, std::map<uint32_t, uint64_t> unlocks, bool final_check);
    void recordRecompUnlock(launcher_state::RecompSession& session, const std::string& raw_key, const std::wstring& title,
                            const std::wstring& description, uint64_t at, std::string_view source, bool toast);
    void applyRecompListToUi(const std::string& key, const Game& game, SteamAchievements list);
    // Unlocks while such a game runs (src/app/achievement_toasts.cpp): its saves are looked at every
    // few seconds; each new one slides in as a card at the bottom right of the game's screen.
public:
    struct AchievementToast {
        std::wstring name, description;
        std::shared_ptr<const std::vector<uint8_t>> icon;
        float percent = -1;                // Players who have it; < 0 unknown.
        uint32_t unlocked = 0, total = 0;  // The game's count with this one; 0 unknown.
        std::wstring heading;              // Another card in the same place: who is calling on Discord.
        bool rare() const { return percent >= 0 && percent < 10.0f; }
    };
    struct AchievementWatchAnswer {
        std::string key;
        uint32_t generation = 0;
        std::filesystem::path state;    // The unlocks file the worker read (empty: none yet).
        uint32_t app_id = 0;
        bool searched = false;          // The game folder was walked again.
        bool changed = false;           // The file was read: `unlocked` holds every earned id.
        std::filesystem::file_time_type written{};
        std::set<std::string> unlocked;
        std::vector<AchievementToast> toasts; // The ones earned since the last answer.
    };
    void achievementWatchAnswered(AchievementWatchAnswer answer);
    void testAchievementToast(const std::wstring& command); // "achievement-test[:name]" (--jump=…).
private:
    struct AchievementWatch {
        std::filesystem::path folder, state;
        uint32_t steam_app = 0;         // A Steam game: the client's own files.
        uint64_t since = 0;             // When it was first seen running (Unix time).
        uint32_t app_id = 0;
        std::filesystem::file_time_type written{};
        std::set<std::string> unlocked;
        bool baseline = false, pending = false;
        uint32_t generation = 0;
        uint64_t next_at = 0, searched_at = 0;
        // What is asked for as a list (achievement_sources.cpp).
        achievement_watch::Source source = achievement_watch::Source::none;
        Game game;
        uint64_t ended_at = 0;          // The game is over: one more list is waited for.
        bool asked_last = false;
    };
    achievement_watch::Source achievementSource(const Game& game) const;
    bool achievementCardsFor(achievement_watch::Source source) const; // As chosen in Ustawienia → System → Osiągnięcia.
    void askAchievementList(const std::string& key, const Game& game, achievement_watch::Source source);
    void watchAchievementList(const std::string& key, AchievementWatch& watch);
    void lastAchievementLook(const std::string& key, AchievementWatch& watch);
    void achievementListSeen(const std::string& key, const SteamAchievements& list);
    void showEarnedAchievements(const Game& game, std::vector<SteamAchievement> earned, uint32_t unlocked, uint32_t total); // Their pictures first, on a worker.
    void gogAchievementEarned(const std::wstring& name);
    static std::wstring toastHeading(const AchievementToast& toast);
    static std::wstring toastNote(const AchievementToast& toast);
    void achievementSound(bool rare); // The chosen one.
    bool achievement_try_rare_ = false; // The trial card: a usual one, then a rare one.
    std::map<std::string, AchievementWatch> achievement_watch_;
    uint32_t achievement_watch_generation_ = 0;
    std::deque<AchievementToast> achievement_toasts_;
    std::unique_ptr<OverlayWindow> toast_window_;
    AchievementToast toast_current_;
    uint64_t toast_id_ = 0, toast_shown_at_ = 0;
    float toast_scale_ = 1;
    bool toast_visible_ = false;
    achievement_toast::Place toast_place_ = achievement_toast::Place::bottom_right;
#ifndef _WIN32
#ifdef LAUNCHME_UI_TEST
    std::function<bool(const achievement_card::Card&)> achievement_card_; // Tests put their own: nothing over the tester's screen.
#else
    std::function<bool(const achievement_card::Card&)> achievement_card_ = achievement_card::show;
#endif
#endif
    // The screen under the card, blurred (frosted glass); taken once, before it comes.
    std::shared_ptr<const std::vector<uint8_t>> toast_backdrop_;
    uint32_t toast_backdrop_width_ = 0, toast_backdrop_height_ = 0;
    RECT toast_rect_{}, toast_backdrop_rect_{};
    void captureToastBackdrop();
    void watchLocalAchievements();
    void queueAchievementToast(AchievementToast toast);
    void showNextAchievementToast();
    LRESULT toastMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    uint32_t plugin_achievements_generation_ = 0;
    std::shared_ptr<launcher_queues::StoreGateway> store_gateway_ = std::make_shared<launcher_queues::StoreGateway>();
    std::optional<plugins::Action> pluginAchievementsProvider(const Game& game) const;
    const PluginAchievements* pluginAchievements(const Game& game) const;
    // Launchme's own updates (src/app/updates.cpp, src/platform/updater.hpp): a look at GitHub's
    // latest release now and then, a notification pointing to Ustawienia → System → Aktualizacje
    // (and the desktop top bar's icon), then one click downloads, checks, swaps the files in and
    // restarts; the new version shows its changes once (Modal::whats_new).
    using UpdateState = launcher_state::UpdateState; // update_state.hpp
    UpdateState update_;
    launcher_state::TransferState transfer_; // Kopia i przenoszenie (transfer.cpp).
    launcher_state::StorageState storage_; // Pamięć masowa (storage.cpp).
    uint64_t play_time_tick_ = 0;
    launcher_state::ProfilesState profiles_; // Who uses this Launchme (profiles.cpp).
    std::wstring app_version_;                      // diagnostics::version(); tests set their own.
    std::filesystem::path update_app_dir_;          // Where launchme.exe lives; tests use a folder of theirs.
    std::function<HttpResponse(const std::wstring&)> update_get_;  // Tests: GitHub's answers.
    std::function<bool(const updater::Release&, const std::filesystem::path&, const std::function<void(uint64_t)>&)> update_download_; // Tests: the package.
    std::function<bool(const std::filesystem::path& exe)> update_restart_; // Starts the new launchme.exe; tests record it.
    update_ui::WhatsNew whats_new_;
    void initializeUpdates();       // At start: the previous update's files away, its changes shown once.
    void tickUpdates();             // The periodic look (never while a game runs).
    void checkForUpdate(bool manual);
    bool betaChannel() const;
    void setBetaChannel(bool beta);
    void updateFound(uint32_t generation, std::optional<updater::Release> release, bool failed);
    void updateAction(bool agreed = false); // The row's or the icon's click: what it brings, then the update.
    void runUpdate(bool agreed);
    bool askUpdate();
    void startUpdate();
    void updateProgress(uint32_t generation, uint64_t done);
    void updateStaged(uint32_t generation, std::wstring error, std::vector<std::filesystem::path> files);
    void installUpdate();
    bool updateAvailable() const;   // A newer version than this one is known.
    float updateFraction() const;   // The download's share, -1 when none runs.
    // System → Aktualizacje's row: its title, help and button.
    std::tuple<std::wstring, std::wstring, std::wstring> updateRow() const;
    void openWhatsNew(std::wstring version, std::wstring text);
    // The Co nowego window with other text: its button (Enter, A) runs `action`, then closes it.
    void openInfoSheet(std::wstring title, std::wstring subtitle, std::wstring text, std::wstring button, std::function<void()> action);
    std::function<void()> info_sheet_action_;
    void acceptWhatsNew();
    void closeWhatsNew();
    void whatsNewKey(WPARAM key);
    void whatsNewClick(float x, float y);
    // background: the desktop pane's selected game; a newer selection drops it from the queue.
    void requestPluginAchievements(const Game& game, bool force = false, bool background = false) { requestPluginAchievements(game, force, background, force); }
    void requestPluginAchievements(const Game& game, bool force, bool background, bool refresh); // refresh: the game is looked up anew too.
    std::string plugin_achievements_focus_; // The pane's game last asked about (once per selection).
    void requestFocusedAchievements(const Game& game);
    bool receivePluginAchievements(const plugins::Result& message);
    // A list (or its failure) arrived in plugin_achievements_[key]: the open card and screen take it.
    void achievementsArrived(const std::string& key);
    // Achievements from outside Steam and the game's saves: Xbox Live's or a plugin's.
    bool externalAchievements(const Game& game) const { return xboxAchievements(game) || pluginAchievementsProvider(game).has_value(); }
    void showAchievementList(const SteamAchievements& list, bool final); // Fills achievements_ (the open screen).
    library_manager_ui::State library_dialog_;
    void openCollectionManager(std::optional<Game> game = {});
    void rebuildCollectionDialog();
    void collectionDialogAccept();
    void collectionDialogBack();
    void collectionDialogEdit(wchar_t ch);
    // Wersje: a game's own ways to start (launch_sets.hpp, launch_sets.cpp).
    bool launchSetsOffered(const Game& game) const;
    std::wstring launchSetsText(const std::string& key) const;
    std::wstring launchSetsOriginal(const Game& game) const; // The game's own options.
    void openLaunchSets(const Game& game);
    void launchSetsType(int field);
    void launchSetsEdit(wchar_t ch);
    void launchSetsPaste();
    void launchSetsKey(WPARAM key, bool repeated);
    void launchSetsClick(int hit);
    void launchSetsAccept();
    void launchSetsBrowse();
    void launchSetsSave();
    bool launchSetsKept(); // Back with something typed: asked for twice.
    // Before a start: W co gramy? (true: asked), the pick, and what it changes in the game's action.
    bool askLaunchSet(const Game& game, bool via_steam);
    void launchSetChosen(int index);
    const launch_sets::Set* launchSet(const std::string& key, int index) const; // Null: the original.
    GameAction launchSetAction(const Game& game, const launch_sets::Set* set);
    void collectionDialogClick(float x, float y);
    // Kolekcje dynamiczne and Zaawansowany filtr (src/app/smart_collections.cpp, library/smart_filter.hpp).
    using RuleTarget = library_manager_ui::RuleTarget;
    SmartMembers smart_members_;          // What each dynamic collection's rules match (refreshSmartMembers).
    smart_filter::Rules library_rules_;   // Tryb TV's library: Zaawansowany filtr for this session.
    smart_filter::Rules desktop_rules_;   // The desktop window's games: likewise.
    smart_filter::Facts smartFacts(const Game& game, const game_index::Record* record) const;
    std::unordered_set<std::string> smartMatches(const smart_filter::Rules& rules, const std::vector<Game>& games) const;
    void refreshSmartMembers();
    void applySmartRules(std::vector<Game>& games, const smart_filter::Rules& rules) const;
    void openRuleEditor(RuleTarget target, std::string collection = {});
    smart_filter::Rules editedRules() const;               // The rules page's rules as they stand.
    void storeRules(const smart_filter::Rules& rules);     // Into its target; the games beneath follow at once.
    void rebuildRulePages();                               // rebuildCollectionDialog's part for the rule pages.
    void ruleDialogAccept(const library_manager_ui::Row& row);
    bool ruleDialogBack();                                 // False: not a rule page.
    // Ulubione switched off (hidden like any collection, Biblioteka → Kolekcje): no stars, no Ulubione shelf
    // or desktop section, nothing to add to it; what it holds stays for when it is on again.
    bool favoritesShown() const;
    // Emulator per gra (src/app/game_emulator.cpp): a ROM game's own emulator over its system's, chosen in
    // Opcje uruchamiania only (launch_choices.cpp).
    struct EmulatorChoice { std::wstring label; std::string id; std::filesystem::path program; bool pick = false; };
    std::vector<EmulatorChoice> gameEmulatorChoices(const Game& game) const; // Empty: no emulated game.
    int gameEmulatorIndex(const Game& game, const std::vector<EmulatorChoice>& choices) const;
    bool gameEmulatorEditable(const Game& game) const;
    GameAction gameEmulatorAction(const Game& game) const;  // Its own emulator's command; empty: the system's.
    void applyGameEmulators(std::vector<Game>& games) const;
    void setGameEmulator(const Game& game, std::optional<LibraryState::GameEmulator> choice);
    void pickGameEmulator(const Game& game, const std::filesystem::path& initial, std::function<void(const std::filesystem::path&)> done);
    bool isFavorite(const Game& game) const;
    void toggleFavorite(const Game& game);
    int favoriteDetailAction() const;
    int collectionsDetailAction() const;
    void collectionChanged();
    // An own collection (local:…) goes: its games' membership, its name, its place and visibility.
    void deleteCollection(const SteamCollection& collection);
    void askDeleteCollection(const std::string& key); // The question first (Usuń kolekcję / Ukryj / Anuluj).
    // Szczegóły → "…" → "Ukryj" / "Pokaż": local visibility; Steam choices are account-scoped.
    // Copies: the game, or every copy of its version group; empty when any of them cannot be
    // hidden here (a Steam shortcut, a catalog entry, hidden or private in its store).
    std::string hiddenKey(const Game& game) const;
    bool locallyHidden(const Game& game) const;
    bool hiddenInSteam(const Game& game) const;
    void startSteamSync();
    void requestSteamSync(bool force = false);
    std::wstring steamSyncStatus() const;
    std::shared_ptr<SteamSyncQueue> steam_sync_queue_ = std::make_shared<SteamSyncQueue>();
    std::optional<steam_sync::Snapshot> steam_sync_snapshot_;
    std::string steam_sync_error_;
    bool steam_sync_cloud_pending_ = false;
    std::vector<Game> hideableCopies(const Game& game) const;
    bool hiddenByFlag(const Game& game) const;
    bool hiddenInLauncher(const Game& game) const;
    void toggleHidden(const Game& game);
    void setHidden(const std::vector<Game>& copies, bool hide);
    // A toast with "Cofnij" (its button, Ctrl+Z, L3): `undo` takes the change back.
    void showUndo(std::wstring title, std::wstring subtitle, std::function<void()> undo);
    bool privateInSteam(const Game& game) const;
    bool canToggleSteamPrivate(const Game& game) const;
    void toggleSteamPrivate(const Game& game);
    // Wyklucz grę (any store, a scanned DRM-free or ROM copy; not a game added by hand, which is removed
    // instead): gone from every view until restored in Biblioteka → Co pokazywać → Wykluczone.
    bool canExclude(const Game& game) const;
    bool excludedGame(const Game& game) const;
    void askExcludeGame(const Game& game); // The question first (PromptKind::exclude).
    void excludeGame(const Game& game);
    void excludeGames(const std::vector<Game>& games);
    void desktopBatch(desktop_ui::Action action, const std::vector<Game>& games);
    std::wstring desktopSearchScope() const;
    void desktopClearScope();
    void restoreExcludedGame(const std::string& key);
    void openExcludedGames(GameSource source);
    uint32_t localPlaytime(const Game& game) const; // Launchme's own count (minutes), never Steam's.
    // Czas gry shown for a game: Steam's value (`steam`), the store's or Launchme's count, the player's own.
    std::optional<uint32_t> gamePlaytime(const Game& game, std::optional<uint32_t> steam = std::nullopt) const;
    // Ostatnio zainstalowane / Najdłużej grane: each game's install time or play time by gameKey for
    // library_view::arrange (library_view.cpp); empty for the other orders.
    std::unordered_map<std::string, uint64_t> orderValues(const std::vector<Game>& games, library_view::Order order) const;
    uint64_t installTime(const Game& game) const;
    mutable std::unordered_map<std::wstring, uint64_t> install_times_; // By path: a folder's creation, read once.
    std::optional<uint32_t> automaticPlaytime(const Game& game, std::optional<uint32_t> steam = std::nullopt) const; // Without the player's own.
    bool playtime_dirty_ = false;
    uint64_t next_playtime_save_ = 0;
    versions::Index versions_;
    std::vector<Game> grouped_library_;
    bool detail_version_selected_ = false;
    int versionsDetailAction() const;
    void openVersions(const Game& game, bool launch);
    // versions_ from public_library_ (Ustawienia → Biblioteka → Łącz wersje tej samej gry; off: only the
    // player's own joins, LibraryState::merged_games).
    void indexVersions();
    void chooseVersion();
    // Połącz z inną grą… (the game's menu): the library dialog's merge page, the games with similar titles
    // first and a search field; a pick joins the two (one tile, Zmień wersję), Rozłącz takes it out again.
    void openMergeDialog(const Game& game);
    void rebuildMergeRows();
    void mergeDialogAccept(const std::string& key);
    void versionsChanged();
    // via_steam: the Steam client even where Aurelia would launch it (its standalone path refused).
    void launchGame(const Game& game, bool via_steam = false);
    void beginClose();
    void tickClose(std::chrono::steady_clock::time_point now);
    void configureGameOverlay();
    bool guideHotkeyWanted() const;
    void updateGuideHotkey();
    void pollGameOverlay();
    bool openGameOverlay(const GameWindow& target, bool widgets_first = false);
    bool overlayRefused(); // The composed window failed: the overlay is open in a plain one now.
    void openOverlayDrawer();
    void closeGameOverlay(bool return_to_game);
    void dismissGameOverlay();
    void tickGameOverlay(uint64_t now);
    void overlayDashboard();
    // Controllers, Sound and Settings opened from Guide over a game: leaving them (back on the home screen) returns to
    // that game instead of staying in the launcher.
    std::optional<GameWindow> overlay_return_;
    void pollOverlayReturn();
    void overlayKey(WPARAM key, bool repeated = false);
    // `chord`: exactly the modifiers of the configured keyboard shortcut are held (Settings, AppSettings::overlay_key).
    void overlayKeyboard(WPARAM key, bool repeated, bool chord);
    bool overlayChordModifiers() const;
    // The pad pair that opens the overlay instead of Guide (AppSettings::overlay_pad); 0 for Guide itself.
    WORD overlayPadPair() const;
    void overlayClick(float x, float y);
    void overlayAccept();
    // The window in front, for the overlay: a game held still counts as itself also once Windows takes it for hung and
    // puts a stand-in in its place, or nothing at all.
    HWND overlayFront() const;
    void pollStillGames();
    std::optional<bool> still_games_; // What Windows was last told; nullopt: nothing since the start.
    game_fps::Reading overlayFps() const; // As it was before the game was held.
    struct { std::string key; game_fps::Reading reading; uint64_t at = 0; } overlay_fps_;
    bool overlayForeground(HWND window) const {
        return gameOverlayOpen() && (window == overlay_target_->window || (game_overlay_ && window == game_overlay_->handle()));
    }
    LRESULT overlayMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    // Widgets kept on the game's screen (AppSettings::hud_pins): a click-through window over the game's monitor.
    void updateHud();
    void tellStartedGame();
    // Ustawienia -> Limit klatek: the limit for the game in front, and what the limiter says about it.
    void updateLimiter();
    int gameFpsLimit(const std::string& game_key) const;
    void limiterForOneGame();
#ifndef _WIN32
    game_hud::Look gameHudLook(const Game& game, const CompatLaunch* compat) const;
#endif
    std::vector<std::wstring> hudBadges() const;
    std::wstring limiterStatus() const;
    Game libraryGame(const std::string& game_key) const;
    std::wstring libraryGameName(const std::string& game_key) const;
    void toggleHudPin(const std::string& id);
    void hudContext(ViewContext& context) const;
    void setHudLevel(AppSettings::HudLevel level);
    void setHudLayout(int layout);
    LRESULT hudMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    std::unique_ptr<OverlayWindow> hud_window_;
    bool hud_visible_ = false, hud_polling_ = false;
    mutable frame_limiter::Controller limiter_;
    frame_limiter::State limiter_seen_ = frame_limiter::State::off;
    uint64_t next_hud_at_ = 0;
    std::wstring hud_signature_;
    int dashboardTileCount() const;
    // What the dialogs, the on-screen keyboard and the toasts are drawn on, for their hit tests: over a desktop page a canvas of their own.
    Viewport dialogViewport() const { return desktop_mode_ && (desktopActive() || desktopSheet()) ? renderer_.desktopModalViewport() : renderer_.viewport(); }
    Viewport drawerViewport() const { return gameOverlayOpen() && game_overlay_ ? game_overlay_->renderer().viewport() : renderer_.viewport(); }
    void invalidateGameOverlay() { if (gameOverlayOpen() && game_overlay_) game_overlay_->invalidate(); }
    std::unique_ptr<OverlayWindow> game_overlay_;
    GameOverlayBackend overlay_backend_;
    GameOverlayMonitor overlay_monitor_;
    GameOverlayMonitor::Snapshot overlay_snapshot_;
    std::optional<GameWindow> overlay_target_;
    std::unique_ptr<game_pause::Pause> overlay_pause_;
    int overlay_selected_ = 0;
    // Kontrolery and Dźwięk as the compact menu over the bar (src/app/device_popup.cpp, src/ui/device_popup.hpp).
    std::optional<device_popup::State> device_popup_;
    uint64_t next_popup_poll_ = 0;
    bool devicePopupWanted() const;
    void openDevicePopup(devices::Panel panel, bool overlay);
    // Znajomi's popup over the bottom bar (friends_popup.cpp) and Dołącz do gry (friend_join.cpp).
    void openFriendsPopup();
    void friendsPopupRefresh();
    void friendsPopupAccept(const device_popup::Row& row);
    void friendsPersonOpen(uint64_t id); // The conversation, or the friend's page.
    void openFriendsList();
    void friendChatPresence();
    void openFriend(const FriendInfo& person);
    bool friendsWanted() const; // The drawer or the popup shows friends: answers are for them.
    bool friendJoinable(const FriendInfo& person) const;
    const FriendInfo* friendToJoin() const; // The chosen friend, when their game can be joined.
    void joinFriend(const FriendInfo& person);
    void closeDevicePopup();
    void devicePopupKey(WPARAM key, bool repeated);
    void devicePopupAccept();
    void devicePopupClick(float x, float y); // Logical coordinates of the window it is on.
    bool devicePopupHover(float x, float y) const;
    void devicePopupVolume(float value);
    void devicePopupFull(devices::Panel panel);
    void pollDevicePopup();
    void devicePopupRepaint();
    device_popup::Layout devicePopupLayout() const;
    bool overlay_fps_focus_ = false; // The glass bar: its FPS card has the focus (Left from the first icon); A opens the widget's options.
    bool overlayFpsCard() const; // The glass bar shows its readouts (and so the FPS card) on this screen.
    // Guide's Przełącz grę (src/app/game_switcher.cpp): the chosen row while its list is open, and the games in it.
    std::optional<int> game_switcher_;
    bool switcher_release_ = false; // A went down on a row: the pick waits for its release (input.cpp).
    std::vector<Game> switcher_games_;
    std::vector<Game> switcherGames() const;
    void openGameSwitcher();
    void closeGameSwitcher();
    void gameSwitcherKey(WPARAM key);
    void gameSwitcherAccept();
    void gameSwitcherContext(ViewContext& context); // The art cache marks what it hands out as used.
    bool overlay_opening_ = false;
    uint64_t overlay_opened_at_ = 0;
    void overlayRefit(); // Its own opening changed the display's mode.
    // A game that minimizes itself when it loses the focus (src/app/overlay_focus.cpp): the overlay stands over it without.
    bool overlay_quiet_ = false;
    uint64_t overlay_pause_at_ = 0, overlay_close_by_ = 0;
    std::unique_ptr<overlay_keyboard::Capture> overlay_keys_;
    void overlayWithoutFocus(const GameWindow& target);
    void overlayKeepGame(uint64_t now);
    bool overlayWaitsForPad(uint64_t now) const;
    void overlayFocusOver();
    // Games in true exclusive fullscreen (src/app/fullscreen.cpp), over which Guide and the counter cannot be seen.
    launcher_state::FullscreenGames fullscreen_games_;
    void fullscreenLook();
    const launcher_state::FullscreenGames::Seen* fullscreenSeen(const std::string& key) const;
    void showFullscreenNotice();
    void fullscreenAnswer(int index); // PromptKind::fullscreen.
    void fullscreenRepair(const std::string& key);
    void fullscreenRestore(const std::string& key, bool notice = true);
    void fullscreenRows(std::vector<drawer_page::Row>& rows, const std::string& key) const;
    // Lossless Scaling (src/app/lossless.cpp).
    launcher_state::Lossless lossless_;
    void losslessFind(bool again = false);
    bool losslessEngine() const { return lossless_scaling::known(lossless_.version) && !lossless_.window_open; }
    void losslessLoad(const Game& game);
    void losslessWant(const Game& game, uint64_t delay_ms);
    void losslessToggle();                                    // From the panel over the game.
    void losslessPanelRows(std::vector<drawer_page::Row>& rows, const std::string& key);
    bool losslessPanelStep(const drawer_page::Row& row, int by); // by 0: the next one, round.
    bool losslessPanelSet(drawer_page::Id id, int value);     // Under "Zaawansowane"; false: not one of them.
    void losslessNote();
    void losslessChanged();
    void losslessOption(custom_game_ui::State& ui);
    void losslessBefore(const Game& game);
    void losslessScale();
    // Its options for the edited game, under the switch while that is on.
    void losslessRows(custom_game_ui::State& ui);
    void losslessShow(custom_game_ui::State& ui) const;
    std::vector<std::wstring> losslessChoices(custom_game_ui::Option::Kind kind, int& chosen) const;
    void losslessChoose(custom_game_ui::Option::Kind kind, int item);
    void losslessTouched(custom_game_ui::Option::Kind kind); // A switch flipped.
    void losslessSave();
    void losslessRefused(lossless_scaling::Applied why);
    void pollLossless();
    bool overlay_closing_ = false;
    GuideMotion overlay_motion_;
    uint64_t overlay_tick_at_ = 0;
    float overlay_ring_time_ = 0; // Guide over a game: the clock of the quick bar's travelling ring light.
    display_mode::Info overlay_display_; // The glass game bar's readouts: the mode of the game's display, read on opening.
    bool overlayGlass() const { return settings_.overlay_style == AppSettings::OverlayStyle::glass; }
    bool guide_timer_active_ = false, guide_hotkey_active_ = false;
    unsigned guide_period_ = 16;   // The Guide timer's current period, ms (paceGuideTimer).
    void paceGuideTimer();
    uint64_t next_overlay_poll_ = 0;
    uint64_t next_guide_hotkey_retry_ = 0;
    ScreenshotsState screenshots_;
    ClipsState clips_;
    std::vector<screenshots::GameInfo> screenshotGameCatalog() const;
    screenshots::ScanOptions screenshotScanOptions() const;
    void addScreenshotFolder(const std::filesystem::path& chosen); // Ustawienia > Zrzuty ekranu: one more folder in the gallery.
    void syncScreenshotThumbnails(bool reset);
    void pumpScreenshotThumbnails();
    void screenshotsArtLost();
    void syncScreenshotGroupCovers();
    void requestScreenshotFull();
    void screenshotSteamState();
    void screenshotToSteam(); // "Dodaj do Steam", then "Pokaż w Steamie".
    void screenshotsStep(int step);
    bool tickScreenshotClip(); // True while it plays.
    void stopScreenshotClip();
    bool screenshotClipToggle(); // Plays on, or holds the picture.
    void screenshotsSetShow(int index);
    // Empties settings_secret_input_ (a saved key or sign-in code) after wiping its characters.
    void clearSecretInput();
    void startRatings();
    std::wstring ratingLabel() const;
    // The details column's Zapisy: "Steam Cloud" when the signed-in Steam account keeps this game's saves there.
    std::wstring steamCloudLabel(const Game& game) const;
    std::wstring ratingUrl() const;
    int ratingDetailAction() const;
    void openRatingSource();
    // Linux (src/app/compat_ratings.cpp): ProtonDB's tier and the Steam Deck rating of a Steam game or
    // a Windows game umu-database knows, once fetched (asked for on a worker the first time; cached
    // for three days); empty until then and on Windows. openProtonDb opens the game's ProtonDB page.
    std::vector<GameBadge> protonDbBadges(const Game& game);
    std::wstring protonDbLabel(const Game& game); // The same in one line.
    void openProtonDb(const Game& game);
    const pcgamingwiki::Facts* pcgwFacts(const Game& game);
    GameBadge antiCheatBadge(const Game& game);
    std::vector<GameBadge> techBadges(const Game& game);
    void refreshBiosIndex(bool notify = false, std::wstring notify_system = {});
    std::wstring biosStatusSummary(std::wstring_view system) const;
    void sunshineSyncLauncherShortcut(bool add);
    void sunshineSyncGameShortcut(const Game& game, bool add);
    void toggleSunshineShortcut(const Game& game);
    void sunshineTestConnection();
    void sunshinePairClientPin(const std::string& pin);
    moonlight::StreamSettings moonlightDefaults() const;
    moonlight::StreamSettings moonlightForGame(const Game& game) const;
    std::wstring moonlightEffectiveHost() const;
    moonlight::ClientInfo moonlightDetectClient() const;
    bool moonlightButtonOffered(const Game& game) const;
    int streamDetailAction() const;
    void moonlightSettingsRows(std::vector<settings_ui::Row>& out);
    bool moonlightSettingChoose(const settings_ui::Row& row);
    bool moonlightSettingToggle(const settings_ui::Row& row);
    void streamDialogRebuildRows();
    void streamDialogStepSetting(int row_index, int step);
    void streamDialogAccept();
    void launchMoonlightStream();
    void streamDialogKey(WPARAM key, bool repeated);
    void streamDialogPad(int dx, int dy, bool accept, bool cancel);
    void streamDialogClick(float x, float y);
    void streamDialogHover(float x, float y);
    // SDK 6 game companion / screen translator host bridge (src/app/translator_overlay.cpp).
    bool pluginCompanionEnabled(const std::string& game_key, const std::string& plugin_id) const;
    void setPluginCompanionEnabled(const std::string& game_key, const std::string& plugin_id, bool enabled);
    void clearTranslationOverlay();
    void applyTranslationOverlay(const std::vector<translator_overlay::Box>& boxes, const std::wstring& status, const RECT* game_rect = nullptr);
    void handlePluginTranslateResult(const plugins::Result& message);
    void triggerScreenTranslation(const std::string& plugin_id, const Game& game, const std::string& mode = "screenshot");
    void tickScreenTranslator();
    std::string translatorCompanionId() const;
    bool translatorConfigured(const plugins::Plugin& plugin) const;
    void translatorPanelRows(std::vector<drawer_page::Row>& rows, const std::string& key);
    bool translatorPanelActivate(const drawer_page::Row& row, const std::string& key);
    bool translatorPanelStep(const drawer_page::Row& row, int by);
    bool translatorPanelSet(drawer_page::Id id, int value);
    void syncItchLibrary();
    void loadCachedItchLibrary();
    // Its installations, in the shared install dialog (src/app/itch.cpp).
    void setItchLibrary(std::vector<Game> games);
    void refreshItchInstalls();
    bool itchBusy() const;
    uint64_t itchKey(const Game& game) const;
    void openItchInstall(const Game& game);
    void itchInstallAccept();
    void itchWork(std::function<void(const itch::InstallOperations&, const gog::InstallRequest&, gog::InstallSnapshot&, const gog::InstallCancel&, const gog::InstallProgress&)> work);
    void itchInstallAnswer(const std::shared_ptr<std::atomic_bool>& job, const gog::InstallSnapshot& answer, bool last);
    int identifyDetailAction() const;
    void openIdentify();
    void openIdentifyFor(const Game& game); // Also from Settings (DRM-free game options).
    // A game Zidentyfikuj grę can name and nothing has yet: no RAWG match the user confirmed, no
    // ScreenScraper / ES-DE details. The game's menu offers it then.
    bool unidentifiedGame(const Game& game) const;
    void closeIdentify();
    void identifySearch();
    void identifyAccept();
    void identifyMove(int amount);
    void identifyClick(float x, float y);
    void identifyEdit(wchar_t character);
    bool libraryControls() const;
    std::string libraryScope() const;
    library_view::Options libraryOptions() const;
    // Settings → Interfejs → Widoki biblioteki: Tryb TV's view of a console's, a collection's or a
    // publisher's library without a view of its own (AppSettings::default_view_*), how many have one,
    // and the reset that makes them all follow it again. kind: "console", "collection", "studio".
    library_view::View defaultLibraryView() const;
    int libraryViewOverrides(std::string_view kind) const;
    void resetLibraryViews(std::string_view kind);
    void recordLibraryGames();
    void refreshRecentGames();
    // Its time in Ostatnio grane: last played; a game not installed, when it was added (only with
    // AppSettings::recent_uninstalled, else 0: not listed).
    uint64_t recentTime(const Game& game) const;
    bool recentHidden(const Game& game) const; // Usuń z ostatnio granych, not played since.
    bool inRecent(const Game& game) const;
    void forgetRecent(const Game& game);
    void rememberPlace();
    void restorePlace();
    void saveLibraryPreferences();
    void initializeLibraryPreferences();
    void pollLibrarySave();
    void focusCard(size_t index, bool reveal = true);
    void applyLibraryOptions();
    bool libraryHorizontal(int amount, bool edge_menu = true);
    bool libraryVertical(int amount);
    bool libraryAccept();
    bool libraryClick(float x, float y, bool double_click = false);
    bool libraryFilteredEmpty() const;
    void clearLibraryFilters();
    // Current library presentation (other screens use grid geometry).
    bool libraryList() const;
    library_view::View libraryView() const;
    library_view::Options libraryPresentation() const;
    bool libraryGrid() const;
    bool libraryGridPosters() const;
    bool libraryGridLandscape() const; // Siatka (or the search results) with 920:430 landscape tiles.
    bool libraryGridBackdrop() const; // TV library grid: the focused game's background behind the covers.
    bool libraryHorizontalCinematic() const;
    bool adjustLibraryView(int amount);
    bool library_view_drag_ = false;
    bool libraryPreview() const;
    bool libraryCinematic() const;
    bool libraryOverview() const;
    bool libraryWall() const;  // Ściana.
    bool libraryAlbum() const; // Szczegółowy → Album.
    bool libraryBookshelf() const; // Półka.
    bool libraryLandscape() const; // Kinowy or Przegląd: 920:430 tiles.
    // The categories of the tab strip: "Wszystkie gry" (empty id), then every shelf with games.
    struct LibraryTab { std::string id; std::wstring title; size_t count = 0; std::wstring mark; }; // mark: a studio's logo.
    std::vector<LibraryTab> libraryTabs() const;
    // libraryTabs() and homeTabs() are asked several times a frame and count whole libraries: their
    // last answer stands while what they read is the same (each list's buffer and size, the screen's
    // place, the language), for 250 ms at most (src/app/library_view.cpp).
    struct TabsMemo {
        std::vector<uint64_t> key;
        uint64_t at = 0;
        std::vector<LibraryTab> tabs;
        template <class Count> const std::vector<LibraryTab>& get(std::vector<uint64_t> asked, uint64_t now, Count&& count) {
            if (at && now - at < 250 && key == asked) return tabs;
            tabs = count();
            key = std::move(asked);
            at = now;
            return tabs;
        }
    };
    mutable TabsMemo library_tabs_memo_, home_tabs_memo_;
    std::vector<uint64_t> tabsKey(bool home) const;
    std::vector<LibraryTab> countLibraryTabs() const;
    std::vector<LibraryTab> collectionTabs() const;
    std::vector<LibraryTab> countHomeTabs() const;
    int libraryTabIndex(const std::vector<LibraryTab>& tabs) const;
    bool libraryListPlus() const;
    bool libraryCoverflow() const;
    bool libraryCarousel() const;
    bool selectedLogoPending() const;
    bool selectedHeroPending() const; // The focused game's own background is on its way (artwork_requests.cpp).
    float library_focus_age_ = 0;
    bool libraryActions() const;
    // Buttons beside the games that take the focus (library_controls_.action): Szczegółowy's
    // primary action (0) and "…" (1), Przegląd's "Szczegóły" (0) and primary action (1).
    bool libraryButtons() const;
    settings_ui::Rect libraryButton(int index) const;
    void bindLibraryLandscape(size_t index, bool replace = false);
    void bindLibraryPoster(size_t index, bool replace = false);
    int libraryColumns() const;
    void openLibraryPanel(library_ui::Panel panel);
    void closeLibraryPanel();
    // The library's own search field (src/app/library_view.cpp): filters the games in place.
    void closeLibrarySearch();
    void applyLibraryQuery();
    // Hit test of a card as drawn: list rows, Flix posters, square cards.
    bool cardHit(size_t index, float x, float y) const;
    // The game menu opens beside the card (XMB, Flix, list) rather than above it.
    bool menuBeside() const;
    std::optional<settings_ui::Rect> libraryMenuAnchor() const;
    bool library_menu_from_action_ = false;
    // Focused game's description in the list view (worker, debounced).
    void requestPreview();
    bool extraPreviewShown() const;
    int achievementPercent(const Game& game) const; // -1 when the game has no known achievement total.
    void flixHero(ViewContext& context);
    bool heroFactsShown() const; // Default home: the focused game's facts under its logo.
    bool psfiveSummaryShown() const; // PSfive: the focused game's short summary over Graj / … (Krótki opis).
    bool mistSummaryShown() const;   // Mist: short description under the logo/stats (Opis gry pod logo).
    void pollGlancePrefetch();       // Idle periodic warm-up of Glance's disk cache when Glance is enabled.
    std::wstring gameSummary(const Game& game); // Krótki opis' text (PSfive, Scena): one language, never switching.
    void applyLibraryFilters(std::vector<Game>& games, uint32_t filters) const; // Filtry (library_view::Filter bits).
    bool desktopFiltered() const; // The desktop window's Zainstalowane or Filtry in force.
    std::vector<desktop_ui::FilterChip> desktopFilterChips() const;
    void desktopOpenFiltersMenu();
    // Szczegóły → Osiągnięcia (src/app/achievements.cpp).
    void initializeAchievements();
    bool achievementsOpen() const { return achievements_.open && (screen_ == ScreenMode::details || psfiveActive()); }
    int achievementsDetailAction() const; // Details action index of the achievements row; -2 without one.
    void openAchievements();
    void closeAchievements();
    void openAchievementCard(int index);  // The achievement's card: larger icon, name, description, date and rarity.
    void closeAchievementCard();          // Back to the list, on the same row.
    void achievementsMove(int amount);
    void achievementsFilterStep(int delta);
    void setAchievementFilter(achievements_ui::Filter filter);
    void applyAchievementFilter();
    void achievementsClick(float x, float y);
    void requestAchievementIcons();
    // Quick vertical scrolling in the library: the screen dims under the focused initial.
    void noteFastScroll();
    std::wstring scrollLetter() const;
    // A card by its identity; in Flix the focused row is searched first (a game can
    // sit in "recently played" and in a collection).
    std::optional<size_t> findCard(const std::string& key, bool selection_key) const;
    // background: the part of the game's background a screen shows ("Popraw kadr" on Tło), else its
    // cover's square.
    void openCropEditor(const Game& game, bool background = false);
    crop_ui::Layout cropLayout() const; // On the current canvas, shaped like the edited window.
    void cropShowFocus();                // The edited focus on the picture being edited.
    ImageBytes crop_background_;         // The background being edited: its saved focus is bound to it.
    void closeCropEditor();
    void cropMove(int horizontal, int vertical);
    void cropTab(int amount);
    void cropReset();
    void cropAccept();
    void cropClick(float x, float y);
    void cropDrag(float x, float y);
    void controller();
    // A direction held while a dialog, menu or screen opens is latched until released, so it
    // does not run on into the new layer; then controllerInput() acts on the reading.
    void controller(const PadReading& state);
public:
    // WM_KEYDOWN / WM_CHAR from Steam's echo of the pad: true when dropped (main.cpp).
    bool padKeyEcho(WPARAM key);
    bool padCharEcho(wchar_t character);
private:
    void controllerInput(const PadReading& state);
    int pad_layer_ = -1;
    bool pad_direction_latched_ = false, pad_direction_held_ = false;
    ULONGLONG pad_direction_since_ = 0; // When the held direction began: repeats speed up after 1.5 s.
    // Pad buttons while a modal layer or the on-screen keyboard is open; false: the screen takes them.
    bool modalPad(const PadReading& state, WORD buttons, ULONGLONG now);
    // Tryb TV's pad cursor (pad_cursor.cpp): L3 + R3 turns it on and off; the left stick moves the pointer,
    // R2 clicks, L2 goes back, the right stick scrolls. Returns the reading left for the screens: without
    // the sticks and triggers it took (and without L3 / R3 until the pair that toggled it is let go).
    PadReading padCursor(const PadReading& state);
    void padCursorOff();
    // Tryb TV's CRT filter (crt.cpp): the settings to the renderer, and a window pixel to where the bent
    // picture drawn there comes from (every pointer position goes through it while the filter is on).
    void applyCrt();
    crt_view::Settings crtSettings() const;
public:
    void crtPoint(float& x, float& y) const;
private:
    struct PadCursor {
        bool on = false, sticks_latched = false, clicking = false, back_held = false;
        float x = 0, y = 0, wheel = 0, click_x = 0, click_y = 0;
        WORD buttons = 0;
        ULONGLONG tick = 0, clicked_at = 0;
    } pad_cursor_;
    void controllerNavigate(int direction); // ±1 horizontal, ±2 vertical, 0 releases the edge latch.
    void navigationBoundary() { navigation_edge_ = true; audio_.edge(); focusBoundary(); }
    navigation_sound::Weight focusWeight() const; // The focused element's sound: a subsection's is lower and quieter.
    // Focus motion (src/app/focus_motion.cpp): quick bar circle, Settings highlights and the
    // experimental spring outline of the focused cover (settings focus_spring).
    void animateMenuFocus(float dt, bool& needs_paint);
    void animateFocus(float dt, float target_x, float target_y, float target_w, float target_h, bool& needs_paint);
    void focusContext(ViewContext& context) const;
    void focusBoundary(); // A list edge was hit in nav_direction_: the outline bumps and glows.
    bool cardFocusVisible() const;
    // Guide/PS short press: back to the home row with the quick bar open (toggle).
    void openGuideMenu();
    // Start/Options short press and short TAB: friends drawer (toggle).
    void toggleFriendsDrawer();
    // Start/Options hold and TAB hold: audio devices panel.
    void openAudioShortcut();
    void pollHoldGestures();
    void openPowerMenu();
    void closePowerMenu();
    void powerMenuMove(int amount);
    void powerMenuAccept();
    void powerMenuClick(float x, float y);
    // The widget on the game's screen: its options in the power menu's layer (src/app/hud_menu.cpp).
    enum class HudAction { level, master, pin, fps_low, frametime, frametime_spike, graph, load, layout, colors, font, background, size, limiter, limit, mode, close, suspend_game, close_game };
    enum class MenuKind { hud, game_close }; // What the layer shows: the widget options, or the close menu of the game behind Guide.
    struct HudMenuRow { HudAction action; std::wstring label; wchar_t icon; bool gap; std::string key; int toggle = -1; std::wstring value; bool danger = false; }; // toggle: -1 none, 0 off, 1 on; value: shown with arrows.
    static constexpr int hud_menu_window = 8; // Rows shown at once; more scroll.
    bool tickPowerEntrance();
    void openHudMenu();
    void openGameCloseMenu(); // Guide's "Zamknij grę": Wstrzymaj (when quick resume is on), Zamknij grę, Anuluj.
    void closeOverlayGame();
    void suspendOverlayGame();
    void buildHudMenu();
    void hudMenuApply(int direction); // 0: choose; -1 / +1: Left / Right.
    void hudMenuFollow();
    int hudMenuVisible() const;
    power_menu::Geometry powerMenuGeometryFor(float width, float height) const;
    size_t powerMenuCount() const;           // Rows of whichever dialog the layer shows.
    std::vector<bool> powerMenuGaps() const; // power_menu::gaps of those rows.
    power_menu::Geometry powerMenuGeometry() const; // Tryb TV's Zasilanie on the current canvas.
    // Steam scan, installation/account poller and artwork downloaders (src/app/library_worker.cpp).
    void startLibraryWorker();
    void initializeMusic();        // music.cpp
    void initializeGameSessions(); // game_sessions.cpp
    // How long a started game's window is handed the focus: normally 15 s; a silent Steam
    // launch (Steam has no foreground permission) waits up to a minute for slow starts.
    static constexpr uint64_t default_focus_ms = 15000, silent_focus_ms = 60000;
    void beginGameSession(const Game& game, uint64_t focus_ms = default_focus_ms, std::shared_ptr<void> job = {});
    // The last game started here ended (`ended_at`, GetTickCount64): the launcher returns to the
    // front when what the game left there holds it: a store client, the desktop, nothing, or the
    // window Windows activated when the game's went away. Never over another program the user chose
    // during play (in front since well before the end); the window then waits behind it.
    void returnFromGame(uint64_t ended_at);
    // Restored, in front and focused now. Windows may refuse a background process the foreground
    // (or a client take it back): retried for return_focus_ms (pollReturnFocus).
    void bringToFront();
    // A program that came to the front at most this long before the game's session ended was put
    // there by the game's end (its window closing, the process shutting down, the 1.5 s stop check).
    static constexpr uint64_t game_exit_window_ms = 10000;
    static constexpr uint64_t return_focus_ms = 2000, return_focus_retry_ms = 250;
    HWND foreground_seen_ = nullptr; // foregroundChanged: the last program window in front, and when.
    uint64_t foreground_seen_at_ = 0;
    uint64_t return_focus_until_ = 0, return_focus_next_ = 0;
    HWND return_focus_from_ = nullptr; // What held the front when the return began.
    void pollReturnFocus();
    // Started with Windows in Tryb TV: the screen is the launcher's, as a console's after power-on.
    // At logon Explorer and other startup programs come forward; the launcher takes the front back
    // until it has held it for startup_front_held_ms, for at most startup_claim_ms, never once a game runs
    // (claimStartupForeground, public: main starts it).
    void pollStartupForeground(uint64_t now);
    static constexpr uint64_t startup_claim_ms = 30000, startup_front_held_ms = 4000, startup_claim_retry_ms = 500;
    uint64_t startup_claim_until_ = 0, startup_claim_next_ = 0, startup_held_since_ = 0;
    bool takeForeground(); // take_foreground_(hwnd_); true once the launcher holds the foreground.
    // Tests record the attempts; empty = takeForegroundWindow (game_sessions.cpp), which UI test
    // builds never run: they never take the user's real foreground.
    std::function<bool(HWND)> take_foreground_;
    HWND frontWindow() const { return foreground_window_ ? foreground_window_() : GetForegroundWindow(); }
    std::set<std::string> launched_here_; // Sessions started by the launcher itself (not adopted).
    // The tray (src/app/tray.cpp). hideToTray: only with the setting on and the icon added. leaveTray:
    // the icon goes and the window is shown again without taking the foreground: on top, or right
    // behind `behind` (a program that keeps the screen).
    bool guideOverlayOn() const { return settings_.guide_overlay && settings_.guide_menu; }
    void hideToTray(const std::wstring& game);
    void leaveTray(HWND behind = nullptr);
    // Each tick: hides once a game started here runs and something else (the game) is in front;
    // shows again when no session is left or the setting was turned off.
    void pollTray();
    void removeTrayIcon();
    bool addTrayIcon();
    bool in_tray_ = false, tray_icon_ = false;
    std::wstring tray_game_;
    // Zamknięcie okna chowa do zasobnika (tray.cpp). closeToTray: requestClose hides the window instead
    // (false: no setting or no icon, it closes). Zamknij launchme (the icon's menu, the power menu) sets
    // quit_requested_ so that the next WM_CLOSE quits.
    bool closeToTray();
    bool tray_closed_ = false;      // Hidden by a close: a game's end leaves it there.
    bool tray_unavailable_ = false; // The icon could not be added (no tray host): no permanent icon.
    bool tray_never_shown_ = false; // Started in the tray: shown the first time in the window's own state.
    bool quit_requested_ = false;
    // The icon's menu (tray_menu.hpp) and what its entries stand for.
    std::vector<tray_menu::Entry> trayMenu();
    void trayCommand(unsigned command);
    std::vector<Game> trayRecentGames() const;
    std::optional<Game> trayPlayingGame() const;
    std::optional<std::wstring> trayDownloads() const;
    std::vector<Game> tray_recent_;
    std::optional<Game> tray_playing_;
    // Each second while the icon is there: its tooltip (the game being played) and, on Linux, its menu.
    void refreshTray();
    std::wstring trayTip() const;
    void trayBalloon(const std::wstring& title, const std::wstring& text);
    std::wstring tray_tip_;
    uint64_t tray_refresh_at_ = 0;
    std::vector<tray_menu::Entry> tray_menu_shown_; // Linux: the menu the tray host has.
    // Shell_NotifyIconW; UI tests record the calls instead of touching the notification area.
    std::function<BOOL(DWORD, NOTIFYICONDATAW*)> tray_call_ = [](DWORD message, NOTIFYICONDATAW* data) { return Shell_NotifyIconW(message, data); };
    void requestGameFocus(const Game& game, uint64_t focus_ms = default_focus_ms);
    void cancelGameFocus();
    void pollGameFocus();
    void applyGameFocus(const GameActivityMessage& message);
    std::string launch_focus_key_;
    uint64_t launch_focus_id_ = 0, launch_focus_until_ = 0;
    // The library's installed games handed to the running-game scan (after buildShelves).
    void updateRunningCandidates();
    void pokeRunningScan();
    void requestMusic();
    void requestSound(SoundCue cue, int index, bool preview);
    void openDevices(devices::Panel panel);
    void deviceMove(int amount);
    void deviceAdjust(int amount);
    void deviceColumn(int direction);
    void deviceSetVolume(bool input, float value);
    void endAudioEditing();
    void deviceDrag(float x, float y);
    void deviceAccept();
    void deviceClick(float x, float y);
    void pollDevices();
    void initializeControllerMonitor();
    void initializeHeadphoneMonitor();
    void requestHeadphonePicture();
    void requestControllerPicture(devices::Picture picture);
    void focusCouchCategory();
    // Kontrolery -> Gdy połączysz dwa pady: what can be chosen (two_pads_category's value, its name).
    std::vector<std::pair<std::string, std::wstring>> twoPadsChoices() const;
    // Obsługa DualSense przez Bluetooth (src/app/dualsense_bt.cpp).
    void readDualSenseStatus();
    void dualSenseControllers(const std::vector<devices::Controller>& pads);
    void showDualSenseOffer();
    desktop_ui::PadTip controllerTip() const;
    void controllerTipAction(bool dismiss);
    void openPadMonitor();
    void dualSenseOfferAnswer(int index); // PromptKind::dualsense_bt.
    void openDualSenseTests(const std::wstring& target);
    void openDualSenseOptions(const devices::Controller& pad);
    void selectDualSenseColor(uint32_t color);
    void sendDualSenseTest(int effect);
    void tickDualSenseDirectTest(const PadReading* reading = nullptr);
    void syncDualSenseColors(bool reset_game = false);
    void syncDualSenseDsxServer();
    void onDualSenseDsxPacket(const dualsense_effects::DsxPacket& packet);
    void resetDualSenseGameOverrides();
    std::wstring dualSenseDsxDescription() const;
    std::wstring dualSensePageSummary() const;
    void openDualSenseSetup(bool enable_after);
    void startDualSenseSetup();
    void onDualSenseProgress(uint64_t generation, dualsense_bridge::Progress progress);
    void dualSenseSetupKey(WPARAM key, bool repeated);
    void dualSenseSetupAccept();
    void dualSenseSetupClose();
    void setDualSenseBridge(bool on);
    void toggleDualSenseBridge();
    void toggleDualSenseSpeaker();
    std::wstring dualSenseRowDescription() const;
    void syncDualSenseBridge(); // Starts or stops the bridge to match the switch and the system.
    void onDualSenseBridgeStarted(uint64_t generation, std::shared_ptr<std::unique_ptr<dualsense_bridge::Client>> client, std::wstring error);
    void onDualSenseBridgeLine(uint64_t generation, const std::string& line);
    void onDualSenseBridgeExit(uint64_t generation);
    void stopDualSenseBridge();
    void sendDualSenseConfigure();
    bool dualSenseToastQuiet(const devices::Controller& pad) const;
    bool dualSenseBridgeOffered() const;  // Opcje uruchamiania shows "Pełna obsługa DualSense po BT".
    bool dualSensePausedForGame() const;  // A running game turned the bridge off for itself.
    void showCategory(size_t index);
    // Motion between screens (motion.cpp).
    bool fadesWanted() const;
    void fadeWindows();                  // A window closed since the last frame: it fades out.
    void slideRow(int direction);        // Another category: its tiles come in from there.
    std::pair<float, float> slideShift() const;
    void rebuildCards(bool preserve_background = true);
    void requestVisibleArt();
    void noteScreen();
    // True when a new download job was queued. `ready_at` delays a background job.
    bool requestArt(const Game& game, CoverMessage::Kind kind, bool background = false,
                    std::chrono::steady_clock::time_point ready_at = {});
    std::vector<Game> backdropGames(const Game& tile);
    void prefetchLibraryArt();
    void prefetchPosters();
    void invalidateArtwork(const Game& game, CoverMessage::Kind kind);
    void retryGameArtwork(const Game& game, bool notify = true);
    bool showNotification(NotificationKind kind, std::wstring title,
                          std::wstring subtitle, float level = 0, NoticeTarget target = {});
    void showVolume(float level, bool muted, bool input = false);
    void pollVolume();
    void finishLaunch();
    void startLaunchAnimation(const Game& game);
    void stopLaunchAnimation();
    void tickLaunchAnimation(std::chrono::steady_clock::time_point now);
    void endLaunchAnimation(); // Its time is up or Back hid it: the home with the started game in front.
    void fadeLaunchAnimation(std::chrono::steady_clock::time_point now); // Starts its fade-out (ends in tick).
    bool launchAnimationMoving(std::chrono::steady_clock::time_point now) const; // A frame is worth painting.
