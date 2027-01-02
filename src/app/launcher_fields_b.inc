// Member fields of Launcher, part 2 (included inside class Launcher).
    notifications_ui::State notification_center_;
    // Flix rows: category index, its cards in cards_ and the first column on screen.
    struct FlixRow {
        size_t category = 0;
        size_t begin = 0, count = 0;
        size_t first = 0;
        std::string id; // Category id: a rebuild keeps the row's scroll.
    };
    std::vector<FlixRow> flix_rows_;
    std::vector<uint32_t> flix_card_rows_; // Row of every card.
    size_t flix_row_ = 0;
    // The unfolded tile (flixUnfoldReady): its card and how far it has opened (0..1); a new focus
    // folds it back first. flix_focus_at_: when the focus last moved, the start of the rest.
    size_t flix_unfold_index_ = SIZE_MAX;
    float flix_unfold_ = 0;
    std::chrono::steady_clock::time_point flix_focus_at_{};
    // Renderer::slotGeneration() right after the last rebuildFlix: unchanged means cards_ and the
    // renderer slots are still that Flix list, so the next rebuild can keep its tiles.
    uint64_t flix_slots_ = ~uint64_t{0};
    // Category id -> game key whose background the row's "Wszystkie" tile shows this session.
    std::unordered_map<std::string, std::string> flix_backdrops_;
    std::mt19937 flix_random_{std::random_device{}()};
    // Metro pages: category index, its tiles in cards_ and their page-space extent.
    struct MetroPage {
        size_t category = 0;
        size_t begin = 0, count = 0;
        float left = 0, right = 0;
        std::string id; // Category id: a rebuild keeps the tiles of an unchanged page.
    };
    struct MetroTile {
        metro_layout::Role role = metro_layout::Role::game;
        metro_layout::Rect rect;
        uint32_t page = 0;
    };
    std::vector<MetroPage> metro_pages_;
    std::vector<MetroTile> metro_tiles_; // One per card.
    size_t metro_page_ = 0;
    float metro_scroll_ = 0; // Page-space x shown at metro_layout::left.
    float metro_tab_ = 0;    // Eased page position: the tab strip glides with the pages.
    // The tab strip has the focus (Up from a page's top row): Left/Right change the page,
    // Down, Enter/A and Back return to its remembered tile.
    bool metro_tabs_ = false;
    uint64_t metro_slots_ = ~uint64_t{0}; // As flix_slots_.
    ViewContext::PluginPill psfive_pill_; // As last drawn.
    float psfive_pill_expand_ = 0;
    int psfive_action_hover_ = -1;
    int psfive_action_ = -1; // PSfive: 0 "Graj", 1 "…" under the row; -1 the tiles have the focus.
    int psfive_top_ = -1;    // PSfive: the focused tab, then the Widgets/Menu icons; -1 none.
    bool psfive_more_hover_ = false; // Open overflow once on pointer entry, not again after Esc.
    bool psfive_top_hover_ = false;
    bool library_state_dirty_ = false, library_state_save_failed_ = false;
    bool library_state_readable_ = true;
    bool restore_pending_ = false, library_transition_ = false, pc_initial_ready_ = false;
    ULONGLONG next_library_save_ = 0;
    uint64_t account_ = 0;
    bool metadata_ready_ = true;
    // Ctrl+H for this session: private_category_ is the last category ("private"); its games are
    // on screen legitimately, so hidden-game cleanups leave them alone.
    bool private_shelf_ = false;
    bool scanning_ = true;
    bool runtime_started_ = false;
    bool fullscreen_ = false;
    bool pad_connected_ = false;
    bool volume_initialized_ = false;
    VolumeLevel last_volume_;
    bool enter_held_ = false;
    float cards_wait_ = 0; // Seconds the row still stands while a game that left it fades (rebuildCards).
    bool pad_enter_hold_ = false; // enter_held_ was started by A on the pad; its release ends it.
    osk::State keyboard_;
    float keyboard_progress_ = 0; // Slide-in of the on-screen keyboard.
    uint64_t keyboard_erase_repeat_ = 0; // Next repeat of a held X (Backspace).
    bool pad_input_ = false;        // The last button/key came from the pad.
    bool text_field_shown_ = false; // A typing field was active on the previous frame.
    bool menu_open_ = false;
    int menu_group_ = -1; // The game menu's open submenu.
    bool quick_open_ = false;
    float quick_progress_ = 0;
    int quick_selected_ = 0;
    bool quick_rest_ = false; // The bar shows what is under Więcej.
    bool category_menu_open_ = false;
    bool category_rail_focus_ = false;
    float category_menu_progress_ = 0;
    float category_highlight_y_ = 0;
    float category_menu_scroll_ = 0;
    int category_cursor_ = 0;
    // Short/hold gestures (src/app/input.cpp). Keyboard TAB = pad Start/Options
    // (friends / audio panel), keyboard Home = pad Guide/PS (menu / power).
    HoldGesture tab_key_, home_key_, pad_start_, pad_guide_;
    // Linux with Steam running: its desktop layout echoes the pad as keys (src/app/pad_key_echo.hpp).
    PadKeyEcho pad_key_echo_;
    ULONGLONG pad_echo_checked_ = 0; // When Steam's process was last looked for.
    bool pad_echo_char_ = false;     // The key just dropped makes a WM_CHAR too (Enter, Tab, Esc…): drop it as well.
    // Power menu: selected row while open, rows offered on this machine.
    std::optional<int> power_menu_;
    std::optional<power_menu::Item> power_confirm_;
    // Its entrance (rising from below as it fades in, as the game menu does): since when it is open.
    bool power_was_open_ = false;
    std::chrono::steady_clock::time_point power_opened_at_{};
    static constexpr float power_entrance_seconds = 0.26f;
    std::vector<power_menu::Item> power_items_;
    MenuKind hud_menu_kind_ = MenuKind::hud;
    int hud_menu_first_ = 0;      // The first row of the window shown.
    bool hud_menu_ = false;       // The layer shows hud_menu_rows_ (the widget's options) instead of power_items_.
    std::vector<HudMenuRow> hud_menu_rows_;
    // Injectable so UI tests never sleep or shut down the machine.
    std::function<std::vector<PowerAction>()> power_actions_ = availablePowerActions;
#ifdef _WIN32
    std::function<windows_hibernation::State()> hibernation_read_ = windows_hibernation::read;
    std::function<windows_hibernation::Result(windows_hibernation::State)> hibernation_change_ = windows_hibernation::change;
    bool hibernation_busy_ = false;
    void changeHibernation(const settings_ui::Row& row);
#endif
    std::function<bool(PowerAction)> power_ = performPowerAction;
    bool friends_open_ = false;
    bool friends_loading_ = false;
    float friends_progress_ = 0;
    float notifications_progress_ = 0;
    int friends_scroll_ = 0;
    size_t friends_cursor_ = 0;
    uint32_t friends_generation_ = 0;
    FriendsResult friends_; // What the list shows: friend_sources_ together, or the chosen network's (composeFriends).
    std::vector<FriendNetwork> friend_networks_{FriendNetwork::steam}; // Asked when the drawer opened.
    std::map<FriendNetwork, FriendsResult> friend_sources_;
    std::map<FriendNetwork, std::chrono::steady_clock::time_point> friend_sources_at_; // Answered at: not asked again within a minute.
    std::set<FriendNetwork> friend_pending_;
    std::optional<FriendNetwork> friend_filter_;
    std::function<FriendsResult(FriendNetwork)> fetch_network_friends_; // Tests: no helper, no network.
    int friends_retries_ = 0; // Asked again after a roster without statuses (Aurelia): twice plainly, then after a reconnect.
    std::chrono::steady_clock::time_point friends_retry_at_{};
    // Drawer dashboard: tiles by default, the Steam friends list after activating its tile.
    bool friends_list_ = false;
    int dashboard_tile_ = 0;
    float dashboard_scroll_ = 0;
    bool dashboard_editing_ = false, dashboard_grabbed_ = false;
    int dashboard_press_source_ = 0, dashboard_pressed_tile_ = -1; // 1 keyboard, 2 pad, 3 mouse.
    uint64_t dashboard_pressed_at_ = 0, dashboard_edit_at_ = 0;
    float dashboard_pointer_x_ = 0, dashboard_pointer_y_ = 0;
    bool dashboard_pointer_release_ = false; // Swallow click-up even after a cancelled overlay drag.
    // Last poll; kept between openings so the tiles never flash empty.
    sensors::Reading sensors_;
    bool discord_running_ = false;
    media_session::State media_; // The system's media session (Multimedia widget), read with the sensors.
    uint64_t dashboard_stick_at_ = 0;
    // Zasilanie and Sieć (drawer_page.cpp): the open page, the last readings, how the system is asked (tests put their own).
    drawer_page::State drawer_page_;
    drawer_page::Id drawer_page_asked_ = drawer_page::Id::note; // The row that asks "once more?" before switching off.
    bool drawer_page_drag_ = false;
    // The side panel (side_panel.cpp): what has the focus outside its contents (-1: nothing), the running games as cards
    // with the last frame of each, the newest screenshots, and the device service's list for its pages.
    struct Panel {
        int rail = -1, recent = -1, shortcut = -1, shot = 0;
        float recent_at = 0, recent_speed = 0; // A spring, as the other lists' focus.
        float recent_fade = 0;
        float section_fade = 1.0f;
        std::vector<Game> games;
        std::map<std::string, ImageBytes> frames;
        std::string asked;                          // The game whose card was held: the next press closes it.
        int press = 0;                              // What holds a card down (dashboardPress's source); negative: it has acted already.
        uint64_t press_at = 0;
        std::vector<std::pair<screenshots::Entry, ImageBytes>> shots;
        uint64_t shots_from = 0;                    // The gallery's revision they were picked from, plus one.
        std::string shots_game;
        std::optional<device_popup::State> devices;
        int tool = 0;                               // The game's page: which of its buttons has the focus.
        int pad_action = 0;                         // Kontrolery: which of a pad's buttons has the focus.
        std::wstring asked_pad;                     // The pad whose disconnecting waits for a second press.
        std::string own_limit;                      // The game whose limit is being set by hand: 30 and 60 are its own values too.
        bool manual = false, from_bar = false;      // The game has a manual; the page was opened from the Guide bar.
        SteamAchievements achievements;             // Of the game below, what is left first.
        std::string achievements_key;
    } panel_;
    // Szukaj (src/app/finder.cpp): a row is a card of the screen or an item of its own.
    struct Finder {
        struct Row { int card = -1, item = -1; };
        std::wstring query; // The rows are for this one.
        std::vector<desktop_ui::QuickItem> items;
        std::array<int, finder::group_count> counts{};
        std::vector<Row> rows;
        int group = 0, focus = 0, action = -1;
        bool installed_focus = false; // Top bar toggle beside the search field.
        int covers = 0; // Okładki: the first rows, as large covers.
        float scroll = 0, scroll_target = 0;
        finder::State view; // Drawn.
    } finder_;
    float details_window_progress_ = 0; // Szczegóły w oknie: the card on its way in.
    uint64_t panel_shot_at_ = 0; // Zrób zrzut ekranu: when the panel is off the game.
    struct ProfileSelection {
        cooling::Choice fan;
        LibraryState::GpuProfile gpu;
        bool operator==(const ProfileSelection&) const = default;
    };
    struct CoolingState {
        cooling::Catalog catalog;
        ProfileSelection draft, applied;
        std::string key;
        bool initialized = false, looking = false, busy = false, remember = false;
        uint64_t refresh = 0;
        struct Job {
            ProfileSelection selection;
            std::string key;
            bool manual = false, remember = false, restore = false;
        };
        std::vector<Job> pending;
        std::map<std::string, cooling::Choice> sessions;
        std::vector<std::string> order;
        std::string original;
#ifndef LAUNCHME_UI_TEST
        std::function<cooling::Catalog()> find = cooling::discover;
        std::function<cooling::Result(const cooling::Choice&, const std::string&)> set = cooling::apply;
#else
        std::function<cooling::Catalog()> find;
        std::function<cooling::Result(const cooling::Choice&, const std::string&)> set;
#endif
    } cooling_;
    void coolingFind();
    bool coolingOffered() const;
    void coolingRows(std::vector<drawer_page::Row>& rows);
    bool coolingStep(const drawer_page::Row& row, int by);
    void coolingPump();
    void coolingStart(const std::string& key);
    void coolingEnd(const std::string& key);
    std::optional<power_plan::Status> power_status_;
    std::optional<radios::Status> radio_status_;
#ifdef LAUNCHME_UI_TEST
    std::function<power_plan::Status()> power_read_;
    std::function<bool(power_plan::Mode)> power_mode_set_;
    std::function<bool(std::optional<int>)> power_limit_set_;
    std::function<radios::Status()> radio_read_;
    std::function<bool(radios::Kind, bool)> radio_set_;
#else
    std::function<power_plan::Status()> power_read_ = power_plan::read;
    std::function<bool(power_plan::Mode)> power_mode_set_ = power_plan::setMode;
    std::function<bool(std::optional<int>)> power_limit_set_ = power_plan::setLimit;
    std::function<radios::Status()> radio_read_ = radios::read;
    std::function<bool(radios::Kind, bool)> radio_set_ = radios::set;
#endif
    std::shared_ptr<std::atomic<uint32_t>> energy_epoch_ = std::make_shared<std::atomic<uint32_t>>(0); // Up with every change made here.
    std::optional<int> power_limit_own_;  // The TDP set here, set again when the charger comes or goes.
    uint64_t power_limit_at_ = 0;         // When the slider's choice is set; 0: nothing waits.
    uint64_t energy_first_at_ = 0, energy_watch_at_ = 0;
    bool energy_busy_ = false;
    std::map<std::string, LibraryState::GamePower> game_power_sessions_; // Running games whose power was changed: what was before.
    DiscordBackend discord_;
    // Opcje uruchamiania's switches (launch_flags.cpp): a launch's log and whether it switched HDR
    // on, by gameKey, until its session ends; the display Launchme switched HDR on for (empty: none).
#ifndef _WIN32
    struct LaunchReport { std::wstring runner, prefix, client, warning, failure; };
    std::unordered_map<std::string, LaunchReport> launch_reports_;
#endif
    struct LaunchRun { std::filesystem::path log; bool hdr = false, dualsense_paused = false; uint64_t started = 0; };
    std::map<std::string, LaunchRun> launch_runs_;
    std::wstring hdr_device_;
    HdrBackend hdr_;
    unsigned launchFlags(const Game& game) const;
    void setLaunchFlags(const std::string& key, unsigned flags);
    // Before a game starts: its log begun (what starts, with `action` when known), HDR switched on.
    void launchFlagsBegin(const Game& game, const GameAction* action);
    void launchFlagsNote(const std::string& key, std::wstring_view line);
    // Its launch failed or its session ended: the log's last line, HDR back off after the last such game.
    void launchFlagsEnd(const std::string& key, std::wstring_view how);
    std::filesystem::path launchLog(const std::string& key) const;
    // Opcje uruchamiania → Skrypty (launch_scripts.cpp): a game's commands before its launch (waited
    // for), after its start and after its exit (src/platform/launch_scripts.hpp), and their tests.
    const LibraryState::LaunchScripts* launchScripts(const std::string& key) const;
    void setLaunchScripts(const std::string& key, LibraryState::LaunchScripts scripts);
    // Runs one of the game's scripts on a worker; `then` runs on the UI thread once it ended (or was
    // left running), also when there is nothing to run. False: nothing ran (`then` already called).
    bool runLaunchScript(const std::string& key, const std::wstring& name, launch_scripts::Phase phase, std::function<void(Launcher&)> then = {});
    // The game's script before its launch: true when one runs and `then` continues the launch after it.
    bool launchScriptBefore(const Game& game, std::function<void(Launcher&)> then);
    void launchScriptsStarted(const Game& game);        // beginGameSession: after the start; its exit is awaited.
    // The graphics card's profile for the time of a game (src/platform/gpu_profiles.hpp).
    void gpuProfilesFind();                              // Once, on a worker: the tool and its profiles.
    void gpuProfileStarted(const std::string& key, const std::wstring& name);
    void gpuProfileEnded(const std::string& key);
    void gpuProfileBack(const std::string& back);        // That one on again, unless another game runs with its own.
    std::wstring gpuProfileLabel(int choice) const;       // launch_choices_.gpu: "Bez zmian", "Profil 2", the name.
    std::function<gpu_profiles::Tool()> gpu_find_ = gpu_profiles::find; // Tests put their own here.
    gpu_profiles::Tool gpu_tool_;
    std::vector<std::string> gpu_choices_;
    bool gpu_looked_ = false;
    struct GpuSession { std::wstring name; std::string back; };
    std::map<std::string, GpuSession> gpu_sessions_;     // Games running with a profile of their own: what follows them.
    void launchScriptsEnded(const std::string& key);    // launchFlagsEnd: the session ended.
    void customEditorTab(custom_game_ui::Tab tab);
    void customEditorTestScript(int field);             // "Testuj" beside a script's field.
    LibraryState::LaunchScripts customEditorScripts() const;
    bool customEditorScriptsValid();
    // Opcje uruchamiania → Mody (game_mods.cpp, game_mods_panel.cpp; Windows only): where a game's mods go,
    // its folder's scan (a worker, once per session and after each change), the badges on its page, the
    // panel's rows and the one install or removal at a time; Ustawienia → Uruchamianie → Mody gier.
    std::filesystem::path modsData() const;
    std::optional<GameModsState::Scanned> modTarget(const Game& game) const;
    void requestModScan(const Game& game);
    std::wstring modTip(const Game& game) const;
    void forgetModScans(const std::string& key);  // Empty key: every game's.
    void modsScanArrived(const std::string& key);
    std::vector<GameBadge> modBadges(const Game& game); // Empty: none, off, or not scanned yet (asks).
    bool modBadgesShown(const Game& game) const;           // Scanned with a badge, and the badges on.
    std::vector<settings_ui::Row> gameModsSettingsRows() const;
    bool gameModsSettingsToggle(const settings_ui::Row& row);
    bool gameModsSettingsChoose(const settings_ui::Row& row);
    bool gameModsSettingsActivate(const settings_ui::Row& row);
    std::string preferredModMethod(game_mods::Mod mod) const;
    void modsPanelOpen(const Game& game);     // openLaunchEditor: offers the tab when the game has a folder.
    void modsPanelAskNothing();               // No row waits for a second press.
    void modsPanelRows(const GameModsState::Scanned* scanned);
    void modsPanelRefresh(bool scan);         // The rows from the last scan (and a new scan when asked).
    std::vector<game_mods::Mod> modsPanelMods() const; // The rows' mods, in order.
    std::vector<std::wstring> modsPanelMethodLabels(int* chosen) const; // The focused row's methods, for its list.
    void modsPanelChooseMethod(int index);
    void modsPanelAction(bool remove);        // Its install/update, or "Usuń" (twice).
    void modsPanelNewest();                   // The mods' newest versions, once.
    void modsPanelOpenFolder();               // "Otwórz folder".
    void modsPanelFolder();                   // "Zmień…": another folder for this game's mods.
    void customEditorTabStep(int step);       // LB / RB, Q / E, Left / Right on a tab: the next tab shown.
    void customEditorSpot(custom_game_ui::Item item, int sub); // The focus on row `sub`'s item.
    void customEditorLink(int index);         // A page behind the tab's own (Muzyka, Dla zaawansowanych, Mody), the collections, the screenshots.
    void customEditorPageBack();
    bool customEditorLeave();                 // Closes it, saved; false: a field to correct.
    void customEditorDiscard();               // "Cofnij zmiany"; a new game's "Anuluj".
    void modsJobDone(uint64_t generation, game_mods::Mod mod, bool remove, game_mods::Outcome outcome);
    GameModsState mods_;
    Game mods_game_; // The panel's game (mods_.key).
    // Tests: the network and the shell of an install (game_mods::defaultServices when empty).
    std::function<game_mods::Services(std::shared_ptr<std::atomic_bool>)> mod_services_;
    bool mods_wait_ = false; // Tests: run the install on the UI thread.
    // Opcje uruchamiania → NFC (src/app/nfc.cpp, src/platform/nfc_reader.hpp): physical NFC cartridges.
    void initializeNfc();
    void shutdownNfc();
    const Game* nfcFindGame(const std::string& key) const;
    std::string nfcTagForGame(const std::string& key) const;
    std::wstring nfcBind(const std::string& key, std::string_view raw_uid);
    void nfcUnbindGame(const std::string& key);
    void nfcPanelOpen(const Game& game);
    void nfcPanelRefresh();
    void nfcPanelTogglePair();
    void nfcPanelUnbind();
    void nfcPanelToggleSuspend();
    void onNfcEvent(nfc::Event event);
    NfcState nfc_;
    nfc::Reader nfc_reader_;
    // Tests: runs a script instead of launch_scripts::run (no PowerShell or shell).
    std::function<launch_scripts::Result(std::wstring command, launch_scripts::Context context)> launch_script_run_;
    bool launch_script_wait_ = false;                   // The script before a launch runs: the launch waits.
    uint64_t script_test_generation_ = 0;
    std::map<std::string, std::wstring> script_sessions_; // Games started here with scripts: gameKey → name.
    // Empty = the real PDH/D3DKMT reader, created on the poll worker. Tests inject a fixture.
    std::function<sensors::Reading()> read_sensors_;
    // Whether the poll worker takes the CPU temperature from MSI Afterburner (AppSettings::cpu_temp_source).
    std::shared_ptr<std::atomic<bool>> afterburner_cpu_ = std::make_shared<std::atomic<bool>>(true);
    // Injectable so UI tests format a fixed moment.
    std::function<SYSTEMTIME()> local_time_ = [] { SYSTEMTIME now{}; GetLocalTime(&now); return now; };
    uint64_t clock_minute_ = 0;   // drawer_clock::minute() of the painted time.
    ULONGLONG clock_check_at_ = 0; // Next GetTickCount64() to compare it with the local time.
    int menu_selected_ = 0;
    // Clock of ambient motion (drift, glow, spinning disc, caret). It only runs while
    // someone watches, so an idle or background launcher stops painting frames and
    // resumes later from the same phase instead of jumping.
    float ambient_time_ = 0;
    std::chrono::steady_clock::time_point last_input_ = std::chrono::steady_clock::now();
    bool idle_trimmed_ = false;
    bool input_seen_ = false; // Until the first key, click or pad press the home stays on its first tile, however Recent re-sorts.
    float arrived_ = 0;
    std::pair<size_t, size_t> grid_near_{0, SIZE_MAX}; // The library's cards stepped last (tick).
    float grid_lag_ = 0, grid_lag_scroll_ = 0;          // How far they still have to go after a scroll.
    size_t entrance_selected_ = 0; // The focus the tile entrance started with (a move ends the entrance).
    // The next tile wave opens a fresh Tryb TV screen (startup, from the desktop window, a new layout):
    // the PS5-like entrance waits a moment on the bare background first. Other rebuilds (another
    // shelf, a filter) start at once.
    bool entrance_lead_ = true;
    bool psfive_intro_ = false; // Set as the launcher starts (psfiveIntro); gone once played or left.
    float detail_ = 0;
    float menu_progress_ = 0;
    float launch_progress_ = 0;
    float launch_age_ = 0;
    bool pending_launch_ = false;
    Game pending_game_;
    std::string launch_played_key_; // Focused in Recent once the cover animation ends.
    std::string launch_artwork_key_;
    struct { Game game; uint64_t until = 0, next = 0; } cancelled_launch_; // Given up before its process was there: closed as it comes.
    std::optional<std::chrono::steady_clock::time_point> launch_animation_started_;
    std::optional<std::chrono::steady_clock::time_point> launch_animation_ending_; // Its fade-out began.
    bool launch_animation_rested_ = false; // Another window (the game) was in front: it rests behind it.
    std::wstring launch_animation_title_;
    std::wstring launch_platform_;
    RECT previous_rect_{};
    std::chrono::steady_clock::time_point enter_started_{};
    std::chrono::steady_clock::time_point last_frame_ = std::chrono::steady_clock::now();
    int controller_direction_ = 0;
    bool navigation_edge_ = false;
    int pad_edge_direction_ = 0;
    int pad_sound_direction_ = 0; // The pad's arrow (VK_*) held for the interface sounds.
    int nav_direction_ = 0; // Last key/pad move between cards: ±1 horizontal, ±2 vertical.
    ULONGLONG nav_direction_at_ = 0; // GetTickCount64() of that move: mouse focus changes get no glow.
    struct FocusRing {
        Spring x, y, width, height;
        float glow = 0, glow_peak = 1; // glow: 1 → 0 fade; peak: 1 at a list edge, 0.5 for a plain move.
        int glow_direction = 0;
        size_t selected = 0;
        bool valid = false;
    } focus_ring_;
    Spring quick_circle_;
    bool quick_circle_valid_ = false;
    struct SettingsMotion {
        Spring pill_top, pill_bottom, rail_focus, row, scroll, height, top_scroll;
        int category = -1;
        bool valid = false;
    } settings_motion_;
    // Menu highlights (focus_motion.cpp): rows by fractional index, frames by their edges.
    struct IndexGlide { Spring value; bool valid = false; };
    IndexGlide menu_glide_, power_glide_, exit_glide_, library_choice_glide_, switcher_glide_;
    IndexGlide device_popup_glide_; // The compact Kontrolery / Dźwięk menu's highlight.
    IndexGlide flix_rail_glide_; // Flix → Pasek boczny: the white disc between its icons.
    IndexGlide settings_choice_glide_; // Settings picker highlight.
    IndexGlide catalog_glide_;         // Katalog's list.
    IndexGlide library_tab_glide_;     // The library's category tab strip.
    IndexGlide main_tab_glide_, main_more_column_, main_more_row_;
    IndexGlide showcase_glide_;        // Gablota's names, by fractional card.
    std::string showcase_list_;        // The list they are of.
    std::string showcase_more_;        // The game whose "…" has the focus.
    IndexGlide home_tab_glide_;        // Flix's "Pasek kategorii" (Metro's glides with metro_tab_).
    IndexGlide library_flow_;          // Półka: Cover Flow's gliding centre (a fractional card index).
    // Settings picker fade (paint.cpp): open or not at the last paint, when that changed, and the
    // row/tile/choice it showed (drawn while it fades out).
    bool settings_picker_open_ = false;
    uint64_t settings_picker_changed_ = 0;
    int settings_picker_row_ = -1, settings_picker_tile_ = 0, settings_picker_choice_ = 0;
#ifdef LAUNCHME_UI_TEST
    bool picker_motion_for_test_ = false; // Captures show pickers settled unless a test asks for the motion.
    bool screen_motion_for_test_ = false; // Captures show screens settled unless a test asks for the transition.
    bool identify_dialog_for_test_ = false; // Tests of the older Identyfikuj grę dialog (where Edytuj metadane cannot open).
#endif
    static constexpr float screen_transition_duration = 0.24f;
    static constexpr float details_transition_duration = 0.46f; // The game's page: what is on it comes up from below, over its picture.
    void beginScreenTransition();
    void syncScreenTransition();
    void snapCardsForTransition();
    ScreenMode transition_screen_ = ScreenMode::shelves;
    float screen_transition_ = 1.0f;
    // motion.cpp: the last frame fades out over the next (ViewContext::fade_serial); the windows open in the last
    // frame; a new row of tiles comes in from the side it lies on; when Enter, A or the mouse was pressed.
    uint32_t fade_serial_ = 0, fade_windows_ = 0;
    float slide_x_ = 0, slide_y_ = 0, slide_age_ = 1;
    int slide_run_ = 0;
    bool slide_down_ = false;
    std::chrono::steady_clock::time_point pressed_at_{};
    bool editor_saved_ = false; // The panel closing now was saved; its last state stays for editor_hold_ seconds.
    float editor_hold_ = 0;
    float wallpaper_zoom_ = 1.0f;
    bool settingsPicking() const;
    struct BoxGlide { SpringBox box; int key = -1; bool valid = false; };
    BoxGlide device_glide_, drawer_glide_, rail_glide_, library_row_glide_, library_action_glide_; // Drawer: x relative to the drawer's left edge.
    BoxGlide psfive_action_glide_; // PSfive: the focus frame between "Graj" and "…".
    BoxGlide details_glide_, artwork_glide_; // Szczegóły: the focus between Back, the buttons and the cards; Zmień grafikę: its rail.
    BoxGlide library_bar_glide_, manager_glide_; // Library top bar; the Kolekcje / Wersje dialog.
    BoxGlide editor_glide_; // Dodaj grę / Opcje uruchamiania in Tryb TV.
    BoxGlide meta_glide_, artwork_cell_glide_, aurelia_glide_, band_glide_; // Edytuj metadane, Zmień grafikę's pictures, Aurelia (Tryb TV), the collection tiles.
    BoxGlide downloads_glide_; // Pobierania: Back or a row.
    BoxGlide achievements_glide_; // Osiągnięcia: Back or the focused row.
    BoxGlide psfive_tab_glide_;   // PSfive top bar: active/focused tab glass pill.
    IndexGlide psfive_top_glide_; // PSfive top bar: Search / Settings white disc.
    // Glassy home state (src/app/glassy.cpp).
    int glassy_top_ = -1, glassy_top_hover_ = -1;
    int glassy_action_ = -1, glassy_action_hover_ = -1;
    int glassy_row_hover_ = -1, glassy_chip_hover_ = -1;
    float glassy_scroll_ = 0, glassy_scroll_target_ = 0;
    float glassy_desc_scroll_ = 0;
    std::string glassy_details_key_;
    std::array<float, 20> glassy_spectrum_{};
    float glassy_visualizer_alpha_ = 0;
    IndexGlide glassy_row_glide_{};
    IndexGlide glassy_top_glide_{};
    IndexGlide glassy_tip_y_{};
    float glassy_tip_alpha_ = 0;
    int glassy_tip_item_ = -1;
    BoxGlide glassy_action_glide_{};
    BoxGlide category_rail_glide_; // Category rail: focused category pill.
    Spring achievements_scroll_glide_;
    bool achievements_scroll_valid_ = false;
    Spring artwork_scroll_glide_;
    bool artwork_scroll_valid_ = false;
    int artwork_scroll_key_ = -1;
    Spring downloads_scroll_glide_;
    bool downloads_scroll_valid_ = false;
    int artwork_hover_cell_ = -1;
    int crop_hover_ = -2;
    int downloads_hover_ = -2;
    std::optional<custom_game_ui::Item> custom_editor_hover_;
    struct PsfiveMenuMotion { Spring row, scroll; bool valid = false; } psfive_menu_motion_;
    Spring psfive_top_opacity_{0.66f};
    Spring friends_scroll_glide_;
    bool friends_scroll_valid_ = false;
    bool friends_tabs_focus_ = false;
    bool friends_back_ = false; // Friends list: Back (top left) has the keyboard/pad focus.
    // Search and Store: Back (top left) has the focus (Up from the first row; with no results the only target).
    bool grid_back_focus_ = false;
    bool searchBackFocused() const { return grid_back_focus_ && !finder_.installed_focus && (screen_ == ScreenMode::search || screen_ == ScreenMode::store); }
    std::function<void()> boundary_feedback_ = [this] { controller_input_.pulseBoundary(); };
    WORD controller_buttons_ = 0;
    ULONGLONG controller_repeat_ = 0;
    ULONGLONG pad_last_seen_ = 0;
    ULONGLONG mouse_transition_until_ = 0;
    // pointerIdle(): when the mouse last moved and where (client pixels); hidden_ while it is hidden.
    ULONGLONG pointer_moved_at_ = 0;
    float pointer_last_x_ = -1, pointer_last_y_ = -1;
    bool pointer_hidden_ = false;

    // ---- Desktop mode (src/app/desktop.cpp, desktop_window.cpp) ----
    // Off until initialize() reads Settings: the UI tests build a Launcher without it and see Tryb TV.
    bool desktop_mode_ = false;
    struct DesktopDrag {
        enum class Kind { none, card, entry, scrollbar, slider, pane } kind = Kind::none; // pane: its left edge.
        float x0 = 0, y0 = 0, x = 0, y = 0; // Logical (desktop) coordinates.
        bool active = false;                // Past the threshold: a drag, not a click.
        int card = -1, row = -1;            // The pressed card / sidebar row.
        float grab = 0;                     // Scrollbar: where the thumb was taken.
        std::vector<std::string> games;     // Selection keys being carried.
        int drop_row = -1;                  // Sidebar row under the pointer that accepts them.
        float reorder_y = -1;               // Collections: the line where the dragged one would land.
        int reorder_before = -1;            // …before this entry (-1: after the last collection).
    };
    std::vector<desktop_ui::Entry> desktop_entries_;
    std::string desktop_section_ = "all";
    std::array<bool, desktop_ui::group_count> desktop_collapsed_{false, false, true, true, true, true, true, true}; // Below Ostatnio grane: folded.
    std::array<float, desktop_ui::group_count> desktop_collapse_anim_{};
    bool desktop_collapse_valid_ = false;
    float desktop_narrow_anim_ = 0;   // The sidebar 0 wide … 1 narrow, easing to settings_.desktop_narrow.
    bool desktop_narrow_valid_ = false;
    float desktop_pane_anim_ = 1;     // The pane 0 out … 1 in, easing to desktopPaneOpen().
    bool desktop_pane_valid_ = false;
    int desktop_columns_ = 0;         // The grid's columns last laid out: a change asks for the new posters' art.
    Spring desktop_active_y_;
    bool desktop_active_y_valid_ = false;
    std::string desktop_drop_flash_id_;
    float desktop_drop_flash_ = 0;
    float desktop_refresh_spin_ = 0, desktop_refresh_angle_ = 0;
    std::unordered_map<std::string, float> desktop_mark_pulse_;
    float favorite_pulse_ = 0;
    std::string favorite_pulse_key_;
    std::unordered_map<uint64_t, float> settings_toggles_; // By settingsToggleKey (launcher_internal.hpp).
    // The focused game's details as the library views with facts show them (paint.cpp), made again only
    // when what they are made from changes: the details read (compared whole), the play time, the
    // game index's revision, the language.
    struct ShownDetails {
        bool valid = false, complete = false, english = false;
        std::string key;
        GameDetails source, details;
        std::optional<uint32_t> playtime;
        uint64_t revision = 0;
    } shown_details_;
    std::string settings_toggles_page_;
    std::wstring desktop_query_;
    size_t desktop_caret_ = 0;
    bool desktop_query_dirty_ = false, desktop_search_focus_ = false;
    std::chrono::steady_clock::time_point desktop_query_edited_{};
    float desktop_scroll_ = 0, desktop_scroll_target_ = 0, desktop_scrollbar_ = 0;
    std::pair<size_t, size_t> desktop_shown_{}; // The cards tickDesktop stepped last.
    ULONGLONG desktop_scrolled_at_ = 0;
    float desktop_sidebar_scroll_ = 0, desktop_pane_scroll_ = 0;
    int desktop_zone_ = 1, desktop_sidebar_focus_ = -1, desktop_pane_focus_ = 0;
    bool desktop_keyboard_ = false;
    desktop_ui::Hit desktop_hover_, desktop_pressed_;
    ULONGLONG desktop_hover_at_ = 0;
    float desktop_tooltip_ = 0;
    std::optional<desktop_ui::Menu> desktop_menu_;
    bool desktop_downloads_open_ = false;
    std::vector<downloads_ui::Row> desktop_download_rows_;
    std::vector<Game> desktop_download_games_;
    ULONGLONG desktop_downloads_at_ = 0;
    DesktopDrag desktop_drag_;
    std::unordered_set<std::string> desktop_marked_;
    size_t desktop_anchor_ = 0;
    std::vector<std::string> desktop_keys_; // Selection keys of cards_, for rebuilds that keep the art.
    float desktop_request_scroll_ = 0; // Where desktopRequestArt last looked…
    int desktop_scroll_dir_ = 1;       // …and which way the grid went since: the look-ahead side.
    // Games whose poster the disk lane did not find (CoverMessage::cache_miss): their square
    // cover stands in until a download brings the poster.
    std::unordered_set<std::string> desktop_poster_missing_;
    uint64_t desktop_slots_ = ~uint64_t{0};
    std::vector<float> desktop_card_hover_;
    std::string desktop_focus_key_, desktop_restore_key_;
    float desktop_arrived_ = 10;
    bool desktop_max_hover_ = false, desktop_max_pressed_ = false, desktop_window_active_ = true;
    GameDetails desktop_details_;
    std::string desktop_details_key_;
    uint64_t desktop_details_revision_ = ~uint64_t{0};
    bool desktop_details_preview_ = false;
    desktop_ui::Layout desktopLayout() const;
    std::vector<desktop_ui::Tool> desktopTools() const;
    std::vector<desktop_ui::Tool> desktopMoreTools() const; // Behind "…".
    // The right pane shows the selected game: none (an empty section) or its ✕ / a click beside the games hides it.
    bool desktop_pane_closed_ = false;
    bool desktop_switching_page_ = false; // Switching between docked desktop pages: never repaint the library in between.
    // The grid's cells (the view menu): posters, squares or landscape; the art kind each one binds.
    CoverMessage::Kind desktopCellKind() const { // The list shows the square cover beside each name.
        return settings_.desktop_view == 1 || settings_.desktop_view == 3 ? CoverMessage::Kind::cover :
               settings_.desktop_view == 2 ? CoverMessage::Kind::landscape : CoverMessage::Kind::poster;
    }
    // A card's own picture: Kontynuuj grę's tiles (the first desktop_continue_count_ cards) the wide one.
    CoverMessage::Kind desktopCardKind(size_t index) const { return index < desktop_continue_count_ ? CoverMessage::Kind::landscape : desktopCellKind(); }
    bool desktopWantsKind(const std::string& key, CoverMessage::Kind kind) const {
        if (kind == desktopCellKind()) return true;
        for (size_t i = 0; i < desktop_continue_count_ && i < cards_.size(); ++i) if (kind == desktopCardKind(i) && gameKey(cards_[i].game) == key) return true;
        return false;
    }
    void desktopOpenViewMenu();
    void desktopSetView(int view);
    bool desktopPaneOpen() const { return settings_.desktop_view != 4 && !cards_.empty() && !desktop_pane_closed_; }
    bool desktopPaneShown() const { return settings_.desktop_view != 4 && !cards_.empty() && (!desktop_pane_closed_ || desktop_pane_anim_ > 0.01f); } // Also while it slides out.
    void desktopOpenToolsMenu();
    // "Jak zacząć" (src/app/getting_started.cpp).
    static int desktopStartCount();
    int desktopStartDone() const;
    bool firstStepDone(int step) const;
    bool desktopStartShown() const;
    std::wstring desktopStartTitle(int step) const;
    void desktopOpenStartMenu();
    void firstStepOpen(int step);
    void startReset();
    std::vector<desktop_ui::MenuItem> desktopGroupItems(const Game& game, int group);
    float desktopScale() const; // Client pixels per desktop DIP.
    void buildDesktopSidebar();
    std::vector<desktop_ui::Row> desktopRows() const;
    int desktopEntryIndex(const std::string& id) const;
    const desktop_ui::Entry* desktopEntry() const;
    std::vector<Game> desktopSource() const;
    std::vector<Game> desktopGames() const;
    bool desktopInstalledOnly() const;
    void setDesktopInstalledOnly(bool on);
    void toggleDesktopInstalled();
    std::vector<Game> allOwnedLibrary() const;
    bool libraryInstalledOnly() const;
    void toggleLibraryInstalled();
    void toggleFinderInstalled();
    void desktopReorderSidebar(const std::string& id, int before);
    bool desktopSideTooltip() const { return settings_.desktop_narrow && desktop_hover_.target == desktop_ui::Target::sidebar_row; }
    bool desktop_sidebar_installed_ = false; // Zainstalowane as the sidebar's counts were made ("150/500").
    mutable size_t desktop_unfiltered_ = 0; // The last desktopGames()' section without its filters (nor the search).
    void rebuildDesktop(bool preserve_background);
    void desktopShowSection(const std::string& id);
    // The sidebar's new parts (desktop_sidebar.cpp): Znajomi, Profil and the recent games' shortcuts,
    // the headings' cogs into Ustawienia, Kontynuuj grę above Wszystkie gry, and the library's place
    // taken by Ustawienia and Profil beside a live sidebar.
    void desktopPickEntry(const desktop_ui::Entry& entry, bool double_click = false);
    void desktopRevealGame(const std::string& key);   // Its card selected (Wszystkie gry when the section lacks it).
    void desktopOpenFriends();
    void desktopGroupSettings(desktop_ui::Group group);
    std::vector<Game> desktop_recent_games_;          // The last three played: the sidebar's and Kontynuuj grę's.
    int desktopActiveEntry() const;
    bool desktopContinueShown() const;
    void desktopRestoreGroups(); // desktop_collapsed_ from settings_ (a start in the desktop window, a switch to it).
    desktop_ui::Table desktop_table_;
    std::vector<desktop_ui::Table::Row> desktop_records_;
    int table_drag_ = -1;
    float table_origin_ = 0, table_width_ = 0;
    void desktopBuildTable(std::vector<Game>& games);
    bool desktop_table_resort_ = false;
    bool desktopRefreshTableRow(size_t index);
    void desktopTableDataArrived(const std::string& key);
    void desktopSaveTable(bool rebuild);
    bool desktopTableClick(float x, float y, bool context, bool twice = false);
    bool desktopTableDrag(float x);
    void desktopColumnAction(int action);
    void desktopTableScroll(float delta);
    size_t desktop_continue_count_ = 0; // Kontynuuj grę: how many of cards_ lead as its wide tiles (rebuildDesktop).
    void desktopBindRecentArt();
    void desktopRecentArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image, CropFocus focus = {});
    std::vector<std::string> desktop_recent_keys_;    // The games of Renderer::desktop_recent_'s slots.
    std::vector<std::wstring> desktop_list_played_, desktop_list_playtime_; // The list view's columns (as cards_).
    void desktopListLabels();
    bool desktopPageDocked() const;  // A desktop page in the library's place (not a dialog).
    bool tickDesktopChrome(float dt); // The sidebar's motion (also beside a page).
    float desktopSheetDock() const;  // Its left edge (the sidebar's right), or 0 (Sheet::dock).
    bool profileDocked() const;          // Profil likewise, over the library beside the sidebar.
    desktop_ui::Rect desktopDock() const; // That place, in desktop DIPs.
    void desktopChromeView(desktop_ui::View& view);  // The sidebar and top bar only.
    bool desktopChromeClick(float mouse_x, float mouse_y, bool double_click); // A click on them over Ustawienia or Profil.
    bool desktopChromeMove(float mouse_x, float mouse_y);
    void desktopLeavePage();
    Viewport profileViewport() const;
    std::pair<float, float> profilePoint(float mouse_x, float mouse_y) const;
    void desktopFocus(size_t index, bool reveal = true);
    void desktopRequestArt();
    // The grid's cards around the view, in the order their art is wanted (desktop.cpp).
    struct DesktopArtRange { size_t first = 0, end = 0, keep_first = 0, keep_end = 0; std::vector<size_t> order; };
    DesktopArtRange desktopArtRange() const;
    uint32_t desktopArtEdge() const; // Decode cap for the grid's posters: a cell's width in pixels.
    bool tickDesktop(float dt);
    void desktopView(desktop_ui::View& view);
    const GameDetails& desktopDetails(const Game& game, bool& loading);
    desktop_ui::Hit desktopHit(float x, float y) const;
    void desktopClick(float mouse_x, float mouse_y, bool double_click);
    void desktopMouseMove(float mouse_x, float mouse_y);
    void desktopContextClick(float mouse_x, float mouse_y);
    void desktopActivate(const desktop_ui::Hit& hit);
    void desktopMove(int dx, int dy, bool extend = false);
    void desktopAccept();
    void desktopBack();
    bool desktopCharacter(wchar_t character);
    void desktopApplyQuery();
    void desktopSearchFocus(bool focus);
    void desktopLaunchSelected();
    void desktopPickSelected(); // Enter/A/double click on a card: the default game action (details or launch).
    void desktopScrollBy(float amount);
    void desktopSetPoster(float width);
    void desktopSetPane(int width);   // The pane's width by its edge; 0 automatic.
    void desktopToggleSidebar();      // Wide ↔ narrow (the toggle by the logo).
    void desktopReflow();             // After the grid's width changed: scroll kept, art asked for.
    void desktopToggleMark(size_t index);
    void desktopMarkRange(size_t from, size_t to);
    std::vector<Game> gacha_catalog_; // Uninstalled, only inside the Gacha source.
    std::vector<Game> pcSourceGames(GameSource source) const;
    std::vector<Game> desktopTargets() const;
    std::vector<Game> desktopGamesOf(const std::vector<std::string>& keys) const;
    std::pair<bool, bool> desktopEmptyButtons() const; // The empty grid's primary and secondary buttons.
    void desktopOpenSubmenu(int index);
    // pane: from the pane's "…" beside Graj, so Szczegóły leads instead of Graj.
    void desktopOpenGameMenu(float x, float y, bool keyboard, bool pane = false);
    bool desktopMenuAllowed(desktop_ui::Action action) const;
    std::vector<Game> pc_tiles_, console_tiles_;
    std::vector<desktop_ui::MenuItem> tile_menu_;
    std::wstring tile_title_;
    bool moving_tile_ = false;
    std::string tile_backdrop_;
    uint64_t tile_art_generation_ = 0;
    std::unordered_map<std::string, uint64_t> tile_logo_generations_;
    void useMemberLogo(const std::string& key, const Game& game);
    std::unordered_set<std::string> loaded_tile_logos_;
    std::string tileKey(const Game& tile) const;
    std::string focusedTileKey() const;
    std::string tileScope(const std::string& key) const;
    std::wstring tileTitle(const std::string& key) const;
    void preparePlatformTiles();
    std::vector<desktop_ui::MenuItem> tileOptions(const std::string& key, bool desktop) const;
    void tileAction(const desktop_ui::MenuItem& item);
    void moveTile(int amount);
    void commitTileMove();
    void tileSettingsRows(const std::function<void(settings_ui::Row)>& add);
    bool tileSettingsActivate(const settings_ui::Row& row);
    void collectionPlaceRows(const std::string& id, const std::function<void(settings_ui::Row)>& add);
    // The browser and Discord inside Launchme (web_panel.cpp).
    launcher_state::WebPanel web_;
    bool webOffered() const;
    bool discordInside() const; // Turned on, for this profile.
    bool webOwns(HWND window) const;
    bool discordDocked() const; // Discord's page in the library's place (desktop window).
    void discordUndock();
    std::vector<web_address::Bookmark> webPages() const;
#ifdef _WIN32
    WebWindow::Options webOptions(WebWindow::Kind kind);
    bool discordShown() const;
    void dockDiscord(); // Its page put where the library stands; out of sight under a menu or a dialog.
    void webFront(WebWindow& window);
#endif
    void webKeep(const std::wstring& url, const std::wstring& title);
    void openWebBrowser(const std::wstring& url = {});
    void openWebDiscord(bool hidden = false);
    void webLeft();
    void webClose();
    bool webPad(const PadReading& state, uint64_t now);
    void tickWeb();
    std::optional<discord_presence::Activity> presenceActivity() const;
    void tickPresence();
    void discordRead(const std::string& json);
    void discordRings(const std::wstring& caller); // Its toast, and a card over the game in play.
    std::wstring discordLine() const;
    void discordRows(std::vector<drawer_page::Row>& rows);
    void discordPictures(std::vector<drawer_page::Row>& rows, const std::vector<std::wstring>& addresses);
    bool discordAccept(const drawer_page::Row& row);
    bool browserTile() const;
    void discordSettingsRows(const std::function<void(settings_ui::Row)>& add);
    void browserSettingsRows(const std::function<void(settings_ui::Row)>& add);
    bool webSetting(const settings_ui::Row& row);
    void openTileSettings(const std::string& key, settings_ui::Page page);
    Game tileArtworkGame(const std::string& key) const;
    void bindTileArtwork(ViewContext& context);
    void loadTileArtwork(const std::string& key, bool logo);
    void setTileArtwork(const std::string& key, bool logo, std::vector<uint8_t> bytes);
    void desktopOpenSectionMenu(int entry, float x, float y);
    void desktopOpenSortMenu();
    void desktopOpenCollectionsMenu(float x, float y);
    std::vector<desktop_ui::MenuItem> desktopCollectionItems(const std::vector<Game>& games) const;
    std::vector<desktop_ui::MenuItem> desktopSaveItems(const Game& game) const; // Zapisy ▸ (desktop_menus.cpp).
    void desktopMenuKey(WPARAM key);
    void desktopMenuPick(desktop_ui::MenuItem item, bool from_sub);
    void desktopCloseMenu();
    SteamCollection desktopFavorites() const;
    const SteamCollection* desktopCollection(const std::string& id) const;
    void desktopSetMember(const std::vector<Game>& games, const SteamCollection& collection, bool member);
    bool desktopMember(const Game& game, const SteamCollection& collection) const;
    void desktopDrop(const desktop_ui::Entry& entry, const std::vector<std::string>& keys);
    void desktopReorder(const std::string& collection, int before);
    void desktopNewCollection(std::vector<Game> games);
    void desktopCollectionDialog(const std::string& id, library_manager_ui::Page page, bool confirm = false);
    void desktopMoveCollection(const std::string& id, int amount);
    void desktopToolPick(desktop_ui::Tool tool);
    void desktopToggleDownloads();
    void desktopRefreshDownloads();
    std::wstring desktopTooltip(const desktop_ui::Hit& hit) const;
    desktop_ui::Rect desktopTooltipAnchor(const desktop_ui::Hit& hit) const;
    void desktopSaveState();
    void desktopRefreshLibraries(); // F5 and Biblioteka's refresh button (desktop_actions.cpp).
    // Pobierania's "Wyczyść listę": game key → its state when put away (shown again once it changes).
    std::unordered_map<std::string, std::wstring> desktop_cleared_downloads_;
    void openDownloadSource(const Game& game, const downloads_ui::Row& row); // Pobierania's row action (downloads.cpp).
    bool desktopDownloadsClearable() const; // The popover's Wyczyść listę: something is not moving.
    // Text selection in the desktop window's fields (desktop_text.cpp).
    struct DesktopText { std::wstring* text = nullptr; size_t* caret = nullptr; bool* all = nullptr; size_t limit = 0; bool multiline = false; int owner = 0; };
    DesktopText desktopText();
    std::pair<size_t, size_t> desktopTextSelection() const;
    void desktopTextChanged(int owner);
    bool desktopTextKey(WPARAM key);
    void desktopTextBeforeTyping();
    void desktopTextPress(float left, float x, float scale, bool double_click, bool title_font);
    bool desktopTextDrag(float mouse_x);
    void desktopTextRelease();
    const std::wstring* desktop_text_field_ = nullptr;
    size_t desktop_text_anchor_ = std::wstring::npos;
    bool desktop_text_drag_ = false, desktop_text_drag_title_ = false;
    float desktop_text_drag_left_ = 0, desktop_text_drag_scale_ = 1;
    // Edytuj metadane (desktop_metadata.cpp): the player's own title and details over the found ones.
    desktop_ui::MetaView desktop_meta_;
    std::string desktop_meta_key_;
    Game desktop_meta_game_; // The edited game, for its Identyfikuj grę.
    // Edytuj metadane's and Dodaj / Edytuj grę's entrance and exit (0 hidden, 1 shown; eased in tick). A closed
    // one is drawn from its last state (meta_closing_, editor_closing_) until it has faded away.
    float meta_motion_ = 0, editor_motion_ = 0;
    desktop_ui::MetaView meta_closing_;
    ImageBytes meta_closing_poster_;
    custom_game_ui::State editor_closing_;
    ImageBytes editor_closing_poster_;
    ImageBytes metaPoster() const; // The edited game's poster, else its cover (art_).
    mutable metadata::Overrides metadata_overrides_; // Read on first use (metadata_overrides.json).
    mutable bool metadata_loaded_ = false;
    const metadata::Override* metadataOverride(const Game& game) const;
    void applyMetadataTitles(std::vector<Game>& games) const;
    void applyMetadataToIndex(game_index::LibraryGame& item, const Game& game) const;
    void forgetTitleLookups(const std::string& key);
    void refreshTitleLookups(); // Once a start: older title overrides get fresh lookups.
    bool metadata_lookups_checked_ = false;
    void desktopMetaOpen(const Game& game);
    void openMetadata(const Game& game); // Tryb TV.
    void metadataKey(WPARAM key, bool repeated);
    void metadataClick(float x, float y);
    void metadataPointer(float x, float y);
    std::optional<uint32_t> desktopSteamPlaytime(const Game& game) const;
    void desktopMetaClose();
    void desktopMetadataChanged();
    void refreshShownNames(); // Copies the open screens hold (details, a system's games, cards) take the library's names.
    void desktopMetaSave();
    void desktopMetaActivate(int item);
    void desktopMetaInsert(std::wstring_view text);
    void desktopMetaChar(wchar_t character);
    bool desktopMetaKey(WPARAM key);
    // Identyfikuj grę in Edytuj metadane (metadata_find.cpp): the databases' games and the stores' details.
    ArtworkHttp metadata_find_get_ = httpGet; // The sources' transport; UI tests answer it themselves.
    uint32_t metadata_find_generation_ = 0;
    bool metaTextFocused() const { return desktop_meta_.find.open ? desktop_meta_.find.focus == meta_find::item::query : desktop_meta_.focus < desktop_ui::meta_fields; }
    void metaFindOpen(bool direct = false);
    void metaIdentifyOpen(const Game& game); // Edytuj metadane opened on Identyfikuj grę (the game's menu, Szczegóły, Dodaj grę).
    void metaFindClose();
    void metaFindSearch();
    void metaFindResults(uint32_t generation, std::vector<std::pair<int, meta_find::Result>> rows, std::wstring error);
    void metaFindThumbs();
    void metaFindThumb(uint32_t generation, const std::wstring& url, ImageBytes bytes);
    void metaFindApply();
    void metaFindIdentified(IdentifyMessage& message);
    std::wstring identityLabel(const Game& game) const; // Under Identyfikuj grę: "RAWG · Hades", or what is missing.
    void metaFindChoose(int index);
    void metaFindInsert();
    void metaFindActivate(int item);
    void metaFindText(std::wstring_view text);
    void metaFindChar(wchar_t character);
    bool metaFindKey(WPARAM key, bool repeated = false);
    bool metaFindPointer(float x, float y, bool press, bool double_click = false, float scale = 0);
    bool desktopMetaPointer(float mouse_x, float mouse_y, bool press, bool double_click = false);
    // Ctrl+K (desktop_quick.cpp): the quick search over the library window.
    desktop_ui::QuickView desktop_quick_;
    ULONGLONG desktop_quick_blink_ = 0; // Its caret's phase.
    void desktopQuickOpen();
    void desktopQuickClose();
    void desktopQuickUpdate();
    void desktopQuickRun(int index, bool play);
    void desktopQuickAct(int index, int action);
    bool desktopQuickKey(WPARAM key);
    void desktopQuickChar(wchar_t character);
    bool desktopQuickPointer(float mouse_x, float mouse_y, bool press, bool double_click = false);
    void pollJumpList();     // Waiting command run once the library holds its game; the list follows Ostatnio grane.
    std::wstring jump_pending_;
    ULONGLONG jump_pending_since_ = 0, jump_list_checked_ = 0;
    // "play:" commands whose sender waits for the game (finishedPlays): its key, when it was asked
    // (0: the game was not found), whether its session has been seen.
    struct PlayWait { std::wstring command; std::string key; ULONGLONG since = 0; bool seen = false; };
    std::vector<PlayWait> play_waits_;
    std::string jump_list_signature_;
    bool desktopOwnInstall(const Game& game) const; // GOG/Epic installed by the launcher: Anuluj opens its dialog.
    bool desktopStoreKey(WPARAM key); // Sklep: arrows walk the results, Enter, Esc; typing stays with the field.
    void desktopLeaveLibrary(); // A page opens over the library: one last frame of it is kept behind the page.
    // Installations under way now, by game key (Steam's observer, Launchme's GOG/Epic installer, Battle.net):
    // the library's cards keep the copy they were built with.
    std::unordered_map<std::string, Installation> desktopInstallations() const;
    void desktopSyncInstallations(); // Cards and the pane follow them (bar and per cent).
    ULONGLONG desktop_install_sync_ = 0;
    std::vector<Game> desktopFavoriteGames() const; // Ulubione as Tryb TV's shelf shows it.
    // Dialogs of the desktop window (desktop_settings.cpp; src/ui/desktop_sheet.hpp).
    float desktop_sheet_scroll_ = 0, desktop_sheet_scroll_target_ = 0;
    Spring desktop_sheet_nav_;
    int desktop_sheet_nav_screen_ = -1;
    desktop_ui::SheetHit desktop_sheet_hover_, desktop_sheet_pressed_;
    // Ekran główny i kolekcje in the desktop window: a home row pressed with the mouse; dragged past a few
    // pixels it is lifted and follows the pointer, let go it is put down (a plain click opens its page).
    struct { bool armed = false; float y = 0; std::string key; } desktop_row_drag_;
    bool desktop_sheet_keyboard_ = false;
    std::string desktop_sheet_page_;
    int desktop_sheet_row_ = -1;
    ULONGLONG desktop_sheet_caret_ = 0;
    bool desktopSheet() const; // A TV screen shown as a desktop dialog (Ustawienia).
    desktop_ui::settings_sheet::Layout desktopSettingsLayout() const;
    settings_ui::Rect desktopPickerAnchor(const desktop_ui::settings_sheet::Layout& layout) const;
    desktop_ui::SheetHit desktopSettingsHit(float x, float y) const;
    void desktopSettingsClick(float mouse_x, float mouse_y, bool double_click);
    desktop_ui::SheetHit desktopHotspotHit(float x, float y) const; // Szczegóły, Zmień grafikę.
    float desktopSheetViewHeight() const;
    void desktopPageActivate(const desktop_ui::SheetHit& hit, bool double_click);
    void desktopSettingsRelease(float mouse_x, float mouse_y);
    void desktopSettingsActivate(const desktop_ui::SheetHit& hit);
    void desktopSettingsMove(float mouse_x, float mouse_y);
    bool desktopSheetWheel(float mouse_x, float mouse_y, int delta);
    LPCWSTR desktopSheetCursor(float mouse_x, float mouse_y) const;
    bool tickDesktopSheet(float dt);
    std::string desktopSettingsPage() const; // Ustawienia's page key: a new one starts at its top.
    void desktopSheetView(desktop_ui::SheetView& view) const;
    // Tryb TV's dialogs drawn as desktop dialogs (desktop_dialogs.cpp): Kolekcje, Dodaj grę, Zidentyfikuj grę.
    desktop_ui::SheetHit desktop_dialog_hover_;
    ULONGLONG desktop_dialog_caret_ = 0;
    bool desktopModalShown() const;
    desktop_ui::SheetHit desktopModalHit(float mouse_x, float mouse_y) const;
    bool desktopModalClick(float mouse_x, float mouse_y, bool double_click);
    bool desktopModalMove(float mouse_x, float mouse_y);
    LPCWSTR desktopModalCursor(float mouse_x, float mouse_y) const;
    bool tickDesktopDialog();
    launcher_state::DescriptionTranslationState description_translation_;
    MusicPlayerState music_;
    // Test seam: inject custom yt-dlp runner for soundtrack player tests.
    game_music::RunProcess music_player_run_;
    // Her downloaded files (companion_assets.cpp): she cannot be switched on before they are here.
    launcher_state::CompanionAssetsState companion_assets_;
    // Gablota's consoles in 3D (console_pack.cpp): the pack, the models read from it, the release dates its order follows.
    launcher_state::ConsolePackState console_pack_;
    std::unordered_map<std::string, int> showcase_dates_; // yyyymmdd by gameKey.
    std::filesystem::path companionAssetsRoot() const;
    std::filesystem::path companionMemoryFolder() const;
    bool companionAssetPresent(companion_assets::Pack pack) const;
    bool companionAssetsReady() const;
    std::vector<companion_assets::Pack> companionAssetUpdates() const;
    void companionAssetsStart();
    void companionAssetsCheck(bool force = false);
    void companionAssetsDownload();
    settings_ui::Row companionAssetsRow() const;
    settings_ui::Row companionTile() const; // Asystent's big tiles.
    settings_ui::Row phoneTile() const;
    // Her own Ollama server (companion_ollama.cpp): its models, their memory, and room for a game.
    launcher_state::CompanionOllamaState companion_ollama_;
    bool companionOllamaHere() const;
    bool companionModelRests() const;
    void companionModelRelease();
    void companionModelUnload(bool for_game);
    void companionModelReturn();
    void companionOllamaLook(bool again = false);
    void companionModelChoose(const std::string& name);
    void companionModelPull(const std::string& name);
    void companionModelPulled(const std::shared_ptr<std::atomic_bool>& stop, const std::string& name, uint32_t status, const companion::ollama::Progress& progress);
    std::vector<settings_ui::Row> companionOllamaRows() const;
    bool companionOllamaSetting(const settings_ui::Row& row);
    // The window (desktop_window.cpp).
    int desktop_strip_hover_ = -1; // Window button hovered over a TV screen in the desktop window.
    float windowDpi() const;
    int windowStripHit(float mouse_x, float mouse_y) const;
    bool windowStripClick(float mouse_x, float mouse_y);
    void applyWindowMode();
    void rememberDesktopWindow();
    RECT desktopWindowRect() const;
    void toggleMaximized();
    // Integracje i AI → Gdzie skończyłeś (src/app/save_resume.cpp).
    SaveResumeState save_resume_;
