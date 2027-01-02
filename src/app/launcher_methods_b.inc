// Private methods and helper types of Launcher, part 2 (included inside class Launcher).
public:
    // Back while it plays (main.cpp: Esc/Backspace, the pad: B); false while too young to dismiss.
    bool launchCancellable() const;
    bool cancelGameLaunch(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    void pollCancelledLaunch(uint64_t now);
    bool dismissLaunchAnimation(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
private:
    void loadFriends(bool retry = false); // retry: the same open drawer asking again after a roster without statuses.
    void loadFriendAvatars(std::vector<FriendInfo> people, uint32_t generation); // On a worker, one message per avatar.
    // Aurelia's roster with everyone offline (its session announces no presence of its own, so Steam
    // sends none): the friends' public profiles say who is online and in which game, then the avatars.
    void loadFriendPresence(std::vector<FriendInfo> people, uint32_t generation);
    void friendPresenceFound(uint32_t generation, std::vector<FriendInfo> people);
    // Friends of the other connected accounts (src/app/friend_networks.cpp).
    std::vector<FriendNetwork> friendNetworks() const;
    void loadNetworkFriends(uint32_t generation);
    void composeFriends();                 // friend_sources_ into friends_, the focused friend kept.
    void friendsEnsureVisible();
    bool friendTabs() const { return friend_networks_.size() > 1; }
    int friendTab() const;                 // 0 all, then friend_networks_.
    void friendsSelectTab(int tab);
    void friendsListClick(float left, float x, float y, bool back);
    bool friendsListHit(float left, float x, float y, bool back) const;
    void startDashboardPoll();
    void stopDashboardPoll();
    void dashboardMove(int horizontal, int vertical);
    void dashboardActivate(int tile);
    friends_layout::dashboard::Layout dashboardLayout() const;
    // The buttons on the tile of the game in play, over it (drawer_page's names for them).
    std::vector<drawer_page::Id> dashboardGameTools() const;
    int dashboardGameToolAt(float x, float y) const; // Coordinates in the active window; -1: none.
    void dashboardGameTool(drawer_page::Id tool);
    int dashboard_tool_ = -1; // While that tile has the focus.
    bool gameWidgetsPlaced() const; // Gra and Zrzut ekranu have places of their own.
    void gameTile(places::Tile& tile);
    std::wstring playedText(const std::string& key) const;
    void overlayShot(); // A screenshot of the game, once the overlay is gone from it.
    void dashboardEnsureVisible();
    void dashboardEdit(bool editing);
    void dashboardReorder(int target);
    bool dashboardSetHidden(int source, bool hide);
    bool dashboardEditing() const;
    bool dashboardPress(int source, bool down, uint64_t now);
    void dashboardPollHold(uint64_t now);
    void dashboardCancelPress();
    void dashboardPointerDown(float x, float y);
    void dashboardPointerMove(float x, float y);
    bool dashboardToggleHidden();
    // The side panel: the drawer with a rail of sections in place of the bottom bar (side_panel.cpp).
    float panelContents() const;
    std::string panelGameKey() const;
    std::vector<side_panel::Item> panelItems() const;
    side_panel::Section panelSection() const;
    int panelIndex(const std::vector<side_panel::Item>& items) const;
    void panelRepaint();
    void panelShow(side_panel::Section section);
    void panelStart();
    void panelRail(int index, bool act);
    std::vector<places::Tile> panelShortcuts() const;
    float dashboardHeight() const;
    int dashboardHit(float drawer_left, float x, float y) const;
    bool panelMove(int horizontal, int vertical);
    bool panelAccept();
    bool panelBack();
    bool panelClick(float x, float y);
    bool panelHover(float x, float y) const;
    void panelGames();
    // The page of the game in play (side_panel_game.cpp).
    void panelGameRows(std::vector<drawer_page::Row>& rows);
    void openGamePage(bool from_bar = false); // from_bar: Back shows the Guide bar again, not the widgets.
    void panelAchievements();
    void panelAchievementsBack();
    void panelManual();
    void overlayDevicesPage(devices::Panel panel);
    void overlayHints(ViewContext& context) const;
    bool drawerHints(ViewContext& context) const; // The open drawer's own; false: it has none of its own.
    void panelFrame(const GameWindow& target);
    void panelRecentRun(int index, bool close);
    bool panelPress(int source, bool down, uint64_t now); // On a card of the running games: a tap goes to it, a hold asks whether to close it.
    void panelPollHold(uint64_t now);
    void panelCancelPress(int source);
    bool panelCardDown(float x, float y);
    void panelDevices(side_panel::Section section);
    void panelShots();
    void panelRows(std::vector<drawer_page::Row>& rows);
    bool panelAdjust(const drawer_page::Row& row, int by);
    void panelHudLevel(int level); // The counter's, from the game's page.
    void panelLimit(int step);    // Brak, 30, 60, Własny: that one gets a slider under it.
    void panelLimitSet(int fps);
    bool panelPageAccept(const drawer_page::Row& row);
    bool tickPanel(float dt);
    void panelContext(ViewContext& context);
    void deviceVolume(device_popup::State& state, float value);
    void deviceAct(device_popup::State& state, const device_popup::Row& row);
    // Settings: a pictured row's choice, and the categories along the top.
    void settingsPicture(settings_ui::Id id, int option);
    void settingsTopStep(int horizontal, int vertical);
    void settingsTopCategory(int amount);
    // The drawer's own pages, Zasilanie and Sieć, and the widgets that open them (drawer_page.cpp).
    bool drawerPageOpen() const { return friends_open_ && !friends_list_ && !plugin_drawer_active_ && drawer_page_; }
    bool dashboardShown() const { return friends_open_ && !friends_list_ && !plugin_drawer_active_ && !drawer_page_; } // The widgets themselves.
    void openDrawerPage(drawer_page::Page page, bool silent = false);
    void closeDrawerPage();
    void drawerPageBuild();
    void drawerPageRepaint();
    void drawerPageMove(int horizontal, int vertical);
    void drawerPageAccept();
    void drawerPageChoose(int option);
    void drawerPageHover(float x, float y); // From the drawer's left edge: the focus follows the pointer, as on the widgets.
    const devices::Controller* panelPad(const std::wstring& id) const;
    void drawerPageDevices(devices::Panel panel);
    void drawerPageClick(float x, float y); // `x` from the drawer's left edge.
    void drawerPageDrag(float x);
    bool powerWidgetOffered() const;
    bool networkWidgetOffered() const;
    void energyTile(DrawerDashboard& board) const;
    void energyRead(std::optional<power_plan::Status> power, std::optional<radios::Status> radio, uint32_t epoch);
    void tickEnergy();
    bool refreshRunning(settings_ui::Id id, GameSource source) const; // refresh_feedback.cpp
    std::wstring refreshLabel(settings_ui::Id id, GameSource source) const;
    size_t refreshCount(settings_ui::Id id, GameSource source) const;
    void refreshAsked(settings_ui::Id id, GameSource source, const std::function<void()>& start);
    void tickRefreshAsked();
    template <class Change> void energyChange(Change change, const wchar_t* failed);
    void powerMode(power_plan::Mode mode);
    void powerLimit(std::optional<int> watts);
    void powerLimitChoose(std::optional<int> watts); // The slider's: set once it stands still.
    void radioSwitch(radios::Kind kind, bool on);
    // The power for the time of a game (LibraryState::GamePower).
    std::string gamePowerKey() const;
    LibraryState::GamePower gamePowerNow() const;
    void powerTouched();
    void gamePowerKeep();
    void gamePowerRemember(bool on);
    void gamePowerApply(const LibraryState::GamePower& wanted);
    void gamePowerStarted(const std::string& key);
    void gamePowerEnded(const std::string& key);
    uint32_t themeBarItem() const;
    bool themeOverlayFocused() const;
    ImageBytes themeOverlayPicture();
    bool themePanelFocused() const;
    void dashboardStick(int16_t ry, uint64_t now);
    void mediaCommand(media_session::Command command);
    void openDiscord();
    void openLibrary();
    void openPcLibrary(GameSource source);
    void refreshPcLibraries();
    void pollPcInstallations();
    void startPcWatcher();
    void initializeGog();
    // EA / Battle.net libraries copied from the store's website (src/app/web_imports.cpp).
    struct WebImportState {
        std::optional<web_import::Snapshot> snapshot; // Last saved import, as read by the PC scan.
        bool awaiting = false;                        // Browser opened, paste field shown.
        bool busy = false;                            // Importing or clearing on a worker.
        uint32_t generation = 0;
    };
    WebImportState& webImport(GameSource source);
    const WebImportState& webImport(GameSource source) const;
    void startWebImport(GameSource source);
    void cancelWebImport(GameSource source);
    void submitWebImport(GameSource source);
    void clearWebImport(GameSource source);
    void openBnetInstall(const Game& game);
    void bnetInstallAccept();
    void bnetInstallProgress(const gog::InstallSnapshot& snapshot);
#ifdef _WIN32
    void openBnetAccount(bool sign_out);
    void importBnetAccount(std::string library);
#endif
    void initializeEpic();
    void epicCommand(epic::Command command, std::string account = {});
    bool chooseEpicAccount(Game& game, library_manager_ui::EpicPick pick, bool via_steam = false);
    void epicAccountChosen();
    void pollEpic();
    // Epic's giveaways: in the library, Glance and the Stores (giveaways.cpp).
    bool giveawaysWanted() const;
    promos::Owned ownedTitles() const;
    std::vector<Game> giveawayGames() const;
    void pollGiveaways();
    void giveawaysArrived(std::optional<std::vector<promos::Offer>> offers);
    void giveawaysChanged();
    std::wstring giveawayNote() const;
    void claimGiveaway(const promos::Offer& offer);
    void claimGiveaway(const Game& game);
    void giveawayFocus(bool active);
    void giveawayOwned();
    void openEpicInstall(const Game& game);
    void epicInstallAccept();
    void syncGogExtras();
    void openGogExtras(const Game& game);
    void askEpicExtras();  // Its optional parts, for the install dialog.
    void takeEpicExtras();
    bool extrasAvailable(const Game& game) const;
    void openExtras(const Game& game);
    void startEpicGame(const Game& game);
    // Amazon Games through the optional Nile helper (src/app/amazon.cpp, src/store/amazon.hpp).
    void initializeAmazon();
    void amazonCommand(amazon::Command command);
    void pollAmazon();
    void openAmazonInstall(const Game& game);
    void amazonInstallAccept();
    bool amazonConnected() const { return !amazon_state_.account.empty(); }
    // The Xbox account through Launchme's Xodus-based helper (src/app/xbox.cpp, src/store/xbox_account.hpp).
    void initializeXbox();
    void xboxCommand(xbox_account::Command command);
    void pollXbox();
    void openXboxInstall(const Game& game);
    void xboxInstallAccept();
    bool xboxConnected() const { return !xbox_state_.account.empty(); }
    // Instalacja przez Launchme is on and the helper can install this account game itself.
    bool xboxOwnInstall(const Game& game) const;
    // Xbox Live's achievements of an account game (helper `achievements`), kept in plugin_achievements_
    // (plugin "xbox") so Details, the achievements screen and the pane show them like a plugin's.
    bool xboxAchievements(const Game& game) const;
    void requestXboxAchievements(const Game& game, bool force);
    void receiveXboxAchievements(xbox_account::AchievementsAnswer answer);
    std::map<uint32_t, std::string> xbox_achievement_keys_; // Title id → the game key asked about.
    // A game Launchme installed whose package has a newer version: Aktualizuj installs into its folder.
    bool xboxUpdateAvailable(const Game& game) const;
    void openXboxUpdate(const Game& game);
    // Aktualizuj of any store (store_updates.cpp): Xbox, Epic, GOG and Amazon installs, a held Steam update.
    bool gameUpdateAvailable(const Game& game) const;
    void openGameUpdate(const Game& game);
    void storeUpdateInstalled(const Game& game);
    void checkStoreUpdates();
    void resetStoreUpdates(GameSource source);
    using UpdateAnswers = std::map<std::string, std::optional<bool>>;
    void storeUpdatesFinished(const std::shared_ptr<std::atomic_bool>& job, const UpdateAnswers& answers);
    // The stored offline lease's end for this game on this PC (0: none, or it ended).
    uint64_t xboxOfflineUntil(const Game& game) const;
    // Szczegóły' badges of an Xbox game: Game Pass, Offline do <data>, Aktualizacja.
    std::vector<std::wstring> xboxBadges(const Game& game) const;
    // Biblioteka → Xbox → Gra offline: asks Microsoft, or (pressed twice) changes the designation.
    void xboxOfflineAction();
    bool xbox_offline_asked_ = false; // Asked once per sign-in.
    void updateSteamInstallations(const LibraryMessage& library);
    void markCompletedInstall(const Game& game);
    uint64_t completedInstallRank(const Game& game) const;
    void pollGog();
    void openGogInstall(const Game& game);
    std::filesystem::path defaultStoreInstallRoot(GameSource source) const;
    std::filesystem::path storeInstallRoot(GameSource source) const;
    std::filesystem::path* storeInstallFolderSetting(GameSource source);
    const std::filesystem::path* storeInstallFolderSetting(GameSource source) const;
    // Steam in Launchme's hands (src/app/steam_install.cpp): the install dialog picks the library
    // (gog_install_ui_ with `steam`), Play on another remembered account's game switches Steam to it.
    bool steamInstallDialogWanted(const Game& game) const;
    bool openSteamInstall(const Game& game); // false: no library known, Steam's own window instead.
    void steamInstallAccept();
    void steamInstallFinished(uint32_t generation, bool ok);
    bool openAureliaInstall(const Game& game); // The same card, for a game Aurelia downloads (src/app/aurelia_ui.cpp).
    void aureliaInstallAccept();
    void aureliaInstallEnded(uint32_t app, const aurelia::Reply& reply);
    bool followAureliaInstall(const Game* now);
    bool steamInstallWorking() const { return gog_install_ui_.steam && !gog_install_ui_.steam_done && (gog_install_ui_.steam_busy || gog_install_ui_.steam_sent); }
    void followSteamInstall(); // What Steam's manifest says of the open dialog's game.
    void askSteamInstallSize();
    bool steamInstallMoving() const { return steamInstallWorking() && gog_install_ui_.steam_progress.phase != InstallPhase::paused; }
    std::optional<steam_accounts::Account> steamSwitchTarget(const Game& game, bool& unremembered) const;
    bool beginSteamAccountSwitch(const Game& game); // false: the launch must not go on.
    void steamSwitchFinished(uint32_t generation, bool ok, const std::wstring& persona);
    void gogInstallAccept();
    void pollGogInstall();
    // Kolejka instalacji (src/app/install_queue.cpp): GOG, Epic, Amazon and Xbox games waiting for the one
    // installer slot, started in turn with the dialog's default folders.
    std::unordered_set<std::string> queued_updates_;
    bool starting_update_ = false, updates_restarting_ = false;
    std::vector<Game> pendingGameUpdates() const;
    void appendUpdates(std::vector<Game>& games, std::vector<downloads_ui::Row>& rows) const;
    void showUpdates(bool enabled, size_t steam = 0);
    void updateAction(size_t index, downloads_ui::Act act);
    void openSteamUpdates(bool restart);
    std::function<bool()> restart_for_updates_ = [] {
        const auto exe = steamExecutable(findSteamRoot());
        if (exe.empty()) return false;
        if (steam_accounts::runningSteamProcess() && !steam_accounts::shutdownSteam(exe, std::chrono::seconds(45))) return false;
        return steam_accounts::startSteam(exe);
    };
    std::deque<Game> install_queue_;
    std::optional<std::string> queue_starting_; // The queued game the slot was just prepared for.
    bool storeInstallBusy() const;
    int installQueuePosition(const Game& game) const; // 1-based; 0: not queued.
    void queueInstall(const Game& game);
    bool unqueueInstall(const Game& game);
    void openStoreInstall(const Game& game);
    void pumpInstallQueue();
    void applyGogInstallProgress();
    void gogCommand(gog::Command command);
    // GOG achievements without Galaxy (src/app/gog_comet.cpp): comet beside a GOG game.
    bool gogCometWanted(const Game& game) const;
    void startGogComet(const Game& game);
    void gogCometPrepared(uint64_t generation, const std::filesystem::path& exe);
    void gogCometStarted(uint64_t generation, std::shared_ptr<gog::Comet> comet);
    void tickGogComet();
    void stopGogComet();
    // GOG Galaxy's stand-in service (src/store/gog_galaxy_service.hpp): Windows installs or removes it
    // once (UAC) from the GOG page; Linux adds it to a GOG game's prefix before the game starts.
    void gogGalaxyServiceRow(std::vector<settings_ui::Row>& rows);
    void gogGalaxyServiceActivate();
    void gogGalaxyServiceFinished(bool install, bool ok);
    void gogGalaxyServiceIntoPrefix(const CompatLaunch& launch);
    // GOG Galaxy's own overlay through comet (src/app/gog_comet.cpp): fetched when switched on;
    // Windows starts it as the game opens its session, Linux runs the game through galaxy-helper.
    bool gogOverlayReady() const;
    void gogOverlayRow(std::vector<settings_ui::Row>& rows);
    void gogOverlayActivate();
    void gogOverlayPrepared(bool ok);
    void gogOverlaySession(uint64_t generation, uint32_t pid);
    void gogOverlayWrap(GameAction& action);
    bool gogOverlayOwnsShiftTab() const; // Shift+Tab belongs to GOG's overlay in its game.
    // User-added games ("Moje gry", src/app/my_games.cpp).
    void loadCustomGames();
    void refreshCustomGames();
    void rebuildCustomLibrary();
    void applyCustomGames();
    void forgetCustomArtwork(const Game& game, bool selections);
    // PC games added by hand identified like DRM-free games (src/app/my_games_identify.cpp): once each,
    // a game without a match again after a week. custom_identified_: the startup pass ran.
    void identifyCustomGames(const std::vector<custom_games::Entry>& entries);
    void customGameIdentified(const std::string& key, const std::optional<rawg::Metadata>& metadata, const GameDetails& details, bool artwork);
    // Uzupełniaj opisy w tle (src/app/background_identify.cpp).
    static bool identifiedInBackground(const Game& game);
    bool gachaCatalogShown(const Game& game) const;
    // From a worker: `key` is being identified (on) or no longer (off); its spinner follows (identifying_).
    static void postIdentifying(HWND hwnd, const std::shared_ptr<std::atomic_bool>& alive, const std::string& key, bool on);
    struct IdentifyingGuard { // On while it lives.
        HWND hwnd; std::shared_ptr<std::atomic_bool> alive; std::string key;
        IdentifyingGuard(HWND window, std::shared_ptr<std::atomic_bool> flag, std::string game) : hwnd(window), alive(std::move(flag)), key(std::move(game)) {
            postIdentifying(hwnd, alive, key, true);
        }
        ~IdentifyingGuard() { postIdentifying(hwnd, alive, key, false); }
        IdentifyingGuard(const IdentifyingGuard&) = delete;
        IdentifyingGuard& operator=(const IdentifyingGuard&) = delete;
    };
    void identifyStoreGames();
    void storeGameIdentified(const Game& game, const std::optional<rawg::Metadata>& metadata, const GameDetails& details, bool artwork);
    bool custom_identified_ = false;
    // `focus`: where the panel opens (a new game: "Wybierz…"; an existing one: its name).
    void openCustomEditor(const std::string& id, std::optional<custom_game_ui::Item> focus = std::nullopt);
    // Dodaj grę deciding by itself: a program (PC), a ROM or disc image (emulated, its console guessed) or a
    // folder (PS3/Wii U, one game's ROM, a PC game's program) (add_game.cpp).
    bool addableFile(const std::filesystem::path& path) const;
    void customEditorApplyFile(const std::filesystem::path& picked);
    void customEditorCyclePlatform(int step);
    // The edited game as the library would hold it (its key: the saved ID or, while adding, the one
    // it will be saved under), named as typed: the poster preview and "Zidentyfikuj grę" use it.
    Game customEditorGame() const;
    // The poster beside the fields: matched by the typed name a moment after typing stops (or the
    // game's own artwork while the name is the one it was matched or identified for).
    void pollCustomEditorPoster();
    void customEditorPosterFound(uint64_t generation, std::wstring name, std::vector<uint8_t> bytes);
    // Tłumacz opisy gier (description_translation.cpp): `text` in the chosen language once translated (asked for here).
    std::wstring translatedDescription(const std::wstring& text);
    std::wstring translatedDescriptionNow(const std::wstring& text, description_translation::Language target); // Unremembered.
    description_translation::Language descriptionLanguage() const;
    bool descriptionsByModel() const;                // The assistant's model, not DeepL.
    std::wstring descriptionTranslationNote();       // Media i dane: who translates, what is done, DeepL's month.
    bool queueDescriptionTranslation(const std::wstring& text, bool first); // first: on screen, ahead of the rest.
    std::wstring storedDescription(const Game& game) const; // Its description already known (no lookup).
    void prefetchDescriptionTranslations();          // The games around the focus, one at a time.
    void pumpDescriptionTranslations();
    void descriptionTranslated(uint32_t generation, const std::string& id, description_translation::Result result, bool cached);
    void descriptionTranslationReset();              // Settings changed: everything is looked at again.
    void customEditorIdentify();                     // "Zidentyfikuj grę" under the poster.
    void customEditorIdentified(const std::string& key); // Zidentyfikuj grę finished: its artwork is the game's.
    // Removes a user-added game with its artwork and history; false when the list could not be saved.
    bool removeCustomGame(const std::string& id);
    // "Usuń z biblioteki" (the game's menu, TV and desktop): a user-added game, after a question.
    bool canRemoveFromLibrary(const Game& game) const;
    void askRemoveFromLibrary(const Game& game);
    // "Opcje uruchamiania…" of a library game (my_games.cpp): user-added, DRM-free and Steam games.
    bool launchEditable(const Game& game) const;
    void openLaunchEditor(const Game& game, custom_game_ui::Tab initial_tab = custom_game_ui::Tab::general);
    // Unified Game Properties helpers (src/app/game_properties.cpp): Ogólne, Grafika, Zapisy i skróty.
    void propsPanelOpen(const Game& game, custom_game_ui::Tab initial_tab);
    void propsLoadMetadata(const Game& game);
    bool propsSaveMetadata();
    void propsRestoreMetadata();
    void propsMetadataAgain(bool titled); // The fields after the overrides changed.
    void propsIdentify();
    void propsLoadArtwork(const Game& game);
    void propsArtAction(custom_game_ui::Item item);
    void propsRefreshExtras();
    void propsExtraAccept(int row);
    void propsReturnIfPending();
    void customEditorCancel(); // Warns once when text fields have unsaved edits.
    // Opcje uruchamiania → Uruchamianie's options (launch_choices.cpp): the emulator, the Steam account,
    // FPS limit, Aurelia, the logs and HDR; the game they belong to and what was chosen.
    struct LaunchChoices {
        Game game;
        struct DisplayPlatformChoice {
            std::wstring value; // Empty = automatic / default; else "PC", "Switch", "N64", ...
            std::wstring label;
            bool divider = false;
        };
        std::vector<DisplayPlatformChoice> display_platforms;
        int display_platform = -1;
        std::vector<EmulatorChoice> emulators;
        int emulator = -1;
        std::filesystem::path picked; // "Inny program…", once picked.
        std::vector<uint64_t> accounts;
        int account = -1;
        std::vector<std::string> epic_accounts;
        int epic_account = -1;
        std::array<int, 2> gpu{};     // The graphics card's profile during the game and after it: 0 = no change, else gpu_choices_[n - 1].
        bool aurelia = false, aurelia_shown = false;
        std::string launch_provider; // A plugin launch provider offered for the game (empty: none).
        bool launch_on = false;      // It is the chosen launch route.
    } launch_choices_;
    void customEditorFlags(custom_game_ui::State& ui, const Game& game);
    void launchChoicesShow(custom_game_ui::State& ui) const;
    void launchChoicesGpu(custom_game_ui::State& ui); // Its rows, once the program that keeps the profiles is found.
    void customEditorOption(int index); // Focus on that option.
    void customEditorOptionStep(int step);
    void customEditorOptionAccept();
    // The frame limit's circles (custom_game_ui::limitRing) and one's own value.
    void customEditorLimitChoose(int ring);
    void customEditorLimitSaved();
    void customEditorLimitStep(int by);
    void customEditorLimitClose(bool set);
    void customEditorLimitKey(WPARAM key, bool repeated);
    // The list a choice or a mod's method opens (custom_game_ui::Dropdown): its items, a step, a pick.
    void customEditorDropdown(custom_game_ui::Item owner, int index);
    bool customEditorScroll(float notches); // Scroll the current editor page if it has a scrolling column.
    void customEditorReveal();              // ...to the focused row.
    void customEditorDropdownMove(int step);
    void customEditorDropdownChoose(int item);
    void customEditorDropdownClose();
    void applyDisplayPlatformChange(const std::string& key);
    void customEditorOptionMore();   // Aurelia's "…": Zarządzaj · Aurelia over the panel.
    void launchChoicesAureliaClosed(); // Its page closed: the switch shows what it left.
    unsigned customEditorFlagBits() const;
    void launchChoicesSave(const std::string& key); // The switches, the scripts, the choices.
    void launchEditorSave();
    std::wstring launchArguments(const Game& game) const; // A Steam game's own launch options; empty: none.
    std::wstring launchProgram(const Game& game) const;   // A store game's custom executable override; empty: none.
    void pickLaunchProgram();
    void clearLaunchProgram();
    void closeCustomEditor();
    void customEditorFocus(custom_game_ui::Item item);
    void customEditorMove(int horizontal, int vertical);
    void customEditorAccept();
    void customEditorInsert(std::wstring_view text);
    void customEditorUpdateSuggestions(bool force = false);
    bool customEditorAcceptSuggestion(int index = -1);
    void customEditorClearSuggestions();
    void customEditorBrowse(bool folder);
    // File picker (src/app/file_browser.cpp). `done` runs once with the chosen path; cancelling
    // never calls it.
    void openFileBrowser(file_browser::Request request, std::function<void(const std::filesystem::path&)> done);
    void closeFileBrowser();
    void fileBrowserPlaces();
    void fileBrowserOpenFolder(const std::filesystem::path& folder, const std::filesystem::path& select = {});
    void fileBrowserSelect(int index);
    void fileBrowserMove(int amount);
    void fileBrowserHorizontal(int amount);
    void fileBrowserAccept();
    void fileBrowserUp();
    void fileBrowserButton(file_browser::Button button);
    void fileBrowserPick(const std::filesystem::path& path);
    void fileBrowserCharacter(wchar_t character);
    void fileBrowserClick(float x, float y, bool double_click);
    void fileBrowserHover(float x, float y);
    void fileBrowserPreview();
    void pollFileBrowserPreview();
    void fileBrowserThumbnails(); // Images: small pictures for the rows in sight, read a few at a time.
    // Settings → "Inny…" colour (settings_color.cpp): live preview, saved by A/Save, dropped by B.
    void openColorEditor(const settings_ui::Row& row);
    void closeColorEditor(bool save);
    void colorEditorPreview();
    void applyAccentColors(); // The renderer's accent and button fill: the desktop window's pair or Tryb TV's.
    void colorEditorMove(int amount);
    void colorEditorAdjust(int amount);
    void colorEditorClick(float x, float y);
    void colorEditorDrag(float x);
    void customEditorSave();
    void customEditorRemove();
    void customEditorClick(float x, float y);
    // Aplikacje (src/app/apps_library.cpp): programs beside the games.
    bool appsShown() const;
    void loadApps();
    void refreshApps();
    std::vector<Game> appLibrary() const;
    std::vector<Game> collapsedLibrary() const; // Wszystkie gry: every public game, one tile a title, no apps.
    void applyApps();
    bool saveApps(apps::Choice next);
    void openApp(const Game& game);
    void removeApp(const Game& game);
    void addApp();
    void addApp(const std::filesystem::path& picked);
    std::wstring appsSummary() const;
    void appsSettingsRows();
    bool appsSettingsActivate(const settings_ui::Row& row);
    // DRM-free folders (src/app/drm_free.cpp): catalog, scans (manual, after startup, while
    // idle) and the Settings → Platformy PC → DRM-free page.
    void loadDrmFree();
    void rebuildDrmLibrary();
    void applyDrmFree(const std::vector<std::string>& artwork_reset = {});
    bool saveDrmFree();
    // manual: every folder again, normal priority. Otherwise only changed folders, gently;
    // idle scans end at the first input.
    void startDrmScan(bool manual, bool idle = false);
    void lookAtDrmFolders();
    void drmFoldersSeen(std::vector<int64_t> stamp);
    void pollDrmFree();
    void drmSettingsRows();
    bool drmSettingsActivate(const settings_ui::Row& row);
    void drmAddRoot();
    void drmAddRoot(const std::filesystem::path& picked);
    void drmIdentified(const Game& game, const rawg::Metadata& metadata);
    std::wstring drmSummary() const;
    void openPlatform(const std::wstring& name);
    // Wydawcy and Developerzy (src/app/studio_libraries.cpp): the studios with a logo, from the game index.
    bool refreshStudios();                       // True when the studios changed.
    bool studiosShown() const { return settings_.show_publishers || settings_.show_developers || settings_.show_companies; }
    // Settings → Biblioteka: Wydawcy, Developerzy, the Steam rows, a hidden studio shown again, the tab
    // icons; false: not one of them.
    bool studioSettingsToggle(const settings_ui::Row& row);
    bool studioMenuTile(const Game& tile) const; // A publisher's or developer's logo (its menu: move, hide).
    // Ikony zamiast nazw (native PSfive and Metro tabs): the icon of a category's tab, 0 for its name.
    wchar_t homeTabGlyph(size_t category) const;
    std::vector<Game> studioGames(const std::string& key) const;
    const std::vector<Game>* consoleGames(const std::wstring& name) const; // A console's or a studio's games.
    Game studioTile(studios::Role role, const studios::Entry& entry) const;
    void requestStudioBadges();
    void showStudios();                          // Every hidden one again (Ustawienia).
    void hideStudio(const std::string& key);
    void moveStudio(const std::string& key, int direction);
    void desktopFilterStudio(const std::wstring& name, std::optional<studios::Role> role = std::nullopt);
    std::vector<std::pair<std::wstring, size_t>> studioSearch(const std::wstring& typed) const;
    bool studioBoard() const { return screen_ == ScreenMode::library && studioCategory(library_category_); }
    static bool studioCategory(const std::string& id) { return id == "publishers" || id == "developers"; }
    // Szukaj gier: the last searches that opened a game (recent_searches.txt), listed under the empty field.
    static constexpr size_t recent_search_limit = 8;
    void loadRecentSearches();
    void saveRecentSearches();
    void rememberSearch();
    bool recentSearchesShown() const;
    bool recentSearchFocused() const;
    bool recentSearchMove(int amount);
    void useRecentSearch();
    void askForgetSearch();
    void forgetSearch(bool all);
    void openSettings();
    // Ustawienia → Integracje i AI (desktop: the companion card's "…" menu).
    void openCompanionSettings();
    void initializeStore();
    void initializePlugins();
    void submitPlugin(plugins::Job job);
    void pluginSettingsRows();
    void pcSettingsRows();
    std::vector<GameSource> platformOrder() const; // Settings → Biblioteka: Steam, DRM-free, then by name.
    bool pcSettingsActivate(const settings_ui::Row& row);
    void openPlatformSettings(GameSource source);
    void cancelPlatformSignIn(GameSource source);
    void setMultimcPath(const std::filesystem::path& picked); // Empty: forget it.
    bool pluginSettingsActivate(const settings_ui::Row& row);
    // A game that runs a Windows program on Linux (a store's, a .exe added by hand or found in a
    // DRM-free folder): its Wine/Proton options apply. Always false on Windows.
    bool compatGame(const Game& game) const;
    // Linux: a Steam game whose own Proton version and launch options Launchme edits where Steam keeps
    // them (steam_game.cpp); false on Windows. compatMenu: the game's menu has "Proton / Wine…".
    bool steamGameConfigurable(const Game& game) const;
    bool compatMenu(const Game& game) const;
    void openSteamGameSettings(const Game& game);
    // Changes waiting for Steam to close: at start and after a queued change, written once it is gone.
    void steamGamePendingWatch();
    // Linux: Ustawienia → Biblioteka → Proton i Wine with a game's own options open (its menu's
    // "Proton / Wine…"); Back from that page leaves Settings.
    void openGameCompatSettings(const Game& game);
    // Linux, a Windows game in the "Opcje uruchamiania" panel: its WINEDLLOVERRIDES and Wine/Proton
    // launch options as Steam writes them (compat_settings.cpp); write false only checks them. A
    // field left as it opened is not saved. No-ops on Windows.
    void compatEditorFill(custom_game_ui::State& ui, const Game& game) const;
    bool compatEditorApply(const custom_game_ui::State& ui, bool write, std::wstring& error, custom_game_ui::Item& field);
    // Właściwości gry → "Proton i zmienne" (game_variables.cpp): offered with the panel, read when its page opens; a
    // switch or a list writes the shared text. varsTyped, varsDiscard, varsClose: a Steam game's, applied once at the end.
    void varsOpen(custom_game_ui::State& ui, const Game& game);
    void varsShow();
    void varsFill();
    void varsAccept();
    void varsDropdown(custom_game_ui::Dropdown& list) const;
    void varsChoose(custom_game_ui::Item owner, int index, int item);
    void varsTyped();
    void varsDiscard();
    void varsClose();
    // Właściwości gry → "Co ta gra ma inaczej" (game_changes.cpp): each setting as a text, empty as in the general ones.
    void changesOpen();
    std::wstring changeValue(launcher_state::GameChange change) const;
    std::wstring changeText(launcher_state::GameChange change, const std::wstring& value) const;
    bool changeSet(launcher_state::GameChange change, const std::wstring& value, const LaunchOptions* from = nullptr);
    void changesRefresh();
    void changesUndo();
    void changesCopy();
    void changesPaste();
    std::wstring launchLimitBlocked(const custom_game_ui::State& ui) const;
#ifndef _WIN32
    std::wstring changesTool() const;
    std::vector<std::string> changesCompat() const;
    std::array<std::wstring, 2> compatEditorTexts(LaunchOptions options) const; // The DLLs and the text of these options.
    std::array<std::wstring, 2> compatEditorDefaults() const;
    void varsSteamLoaded();
    void varsWrite(const std::string& text);
    std::vector<steam_game_config::Tool> steamGameTools(const std::string& chosen) const;
#endif
#ifndef _WIN32
    // Ustawienia → Proton i Wine: the tools, their downloads, the prefix manager and the Wine/Proton
    // options as an accordion (compat_settings.cpp; workers and installers: compat_workers.cpp;
    // rows: compat_rows.cpp; actions: compat_activate.cpp).
    bool compatSettingsPage() const;
    void compatSettingsRows();
    bool compatSettingsActivate(const settings_ui::Row& row);
    void compatLoadTools();
    void compatLoadReleases(const std::string& source, bool refresh);
    void compatInstall(const compat_tools::Release& release);
    void compatMeasure(const std::filesystem::path& prefix);
    void compatPrefixAction(const std::filesystem::path& prefix, const std::string& action, const std::vector<std::string>& arguments = {});
    void compatCopyPrefix(const std::filesystem::path& prefix);
    std::wstring compatPrefixName(const launch_options_store::PrefixEntry& entry) const;
    std::wstring compatToolName(const std::string& id) const;
    bool compatSaveOptions(const std::string& key, const std::function<bool(LaunchOptions&)>& change);
    CompatLaunch compatPrefixLaunch(const std::filesystem::path& prefix) const;
    // A game's own override (Row::reset) back to the default.
    bool compatResetOption(const settings_ui::Row& row);
    // Protontricks for any game: winetricks with the game's own Proton or Wine, prefix and umu ID
    // ("winetricks"), or a Wine program ("winecfg"...) in its prefix.
    void compatGameTool(const Game& game, const std::string& action, const std::vector<std::string>& arguments = {});
    // Dodaj grę z instalatora: the installer runs in a new prefix named after the game; once it ends
    // the game's program is picked inside that prefix and added as a game of its own, in it.
    void compatInstallGame();
    void compatRunInstaller(const std::filesystem::path& installer, const std::string& store = {});
    void compatInstallerFinished(const std::filesystem::path& prefix, const std::wstring& name, uint64_t started, const std::string& store);
    // Sklepy i launchery: a store launcher's official installer, downloaded, then compatRunInstaller.
    void compatInstallStore(const std::string& id);
    // A Windows game's Proton or Wine is on this computer (its own, the default, or any found).
    bool compatToolReady(const Game& game) const;
    void compatRefreshDatabase(); // umu-database's CSV (protonfixes IDs of store games), once a day.
    // GE-Proton → Aktualizuj automatycznie: the newest release downloaded when one is in use (once a day; `now`: at once).
    void compatAutoUpdate(bool now = false);
    // None is: the newest GE-Proton is downloaded (as from Settings) and the game starts after it.
    void compatProvision(const Game& game);
    // The anti-cheat runtime (compat_tools::eac_runtime / battleye_runtime) the game's options ask for
    // that neither Steam nor Launchme has; empty when none is missing.
    std::string compatMissingRuntime(const Game& game) const;
    void compatProvisionRuntime(const Game& game, const std::string& name); // Downloads it, then starts the game.
    // An Xbox game Launchme installed names Microsoft's Visual C++ runtime as a package dependency the
    // Xbox app would add: winetricks puts vcrun2022 into its prefix once (winetricks checks its
    // downloads' SHA-256), then the game starts. Without winetricks the game starts as it is.
    bool compatNeedsVcRuntime(const Game& game) const;
    void compatProvisionVcRuntime(const Game& game);
#endif
    // A game added without the editor (from an installer): saved and in the library; its id, or
    // empty when the list cannot be saved.
    std::string addCustomGame(custom_games::Entry entry);
    // Kopie zapisów (src/app/save_backups.cpp): a game's saves backed up or restored, PC games through
    // Ludusavi, emulated ones by Launchme; quiet: no notice unless it worked (after a game); backup: the
    // one to restore (Ludusavi's ID or Launchme's folder name; empty: the newest).
    std::filesystem::path ludusaviProgram() const;
    void installLudusavi();
    void openLudusavi();
    void gameSaves(const Game& game, bool restore, bool quiet, const std::wstring& backup = {});
    void emulatorGameSaves(const Game& game, bool restore, bool quiet, const std::wstring& backup);
    void askRestoreSaves(const Game& game); // A question first: restoring overwrites the current saves.
    void loadLudusaviTitles();
    void saveLudusaviTitles() const;
    void saveChooseEmulatorFolder(const std::string& key);
    std::map<std::string, std::wstring> ludusavi_titles_; // Game key → Ludusavi's title, once found (ludusavi-titles.tsv).
    bool ludusavi_titles_loaded_ = false;
    bool ludusavi_busy_ = false;                          // Its download.
    std::map<std::string, std::wstring> save_backup_states_; // Game key → the pane's line: running, or this session's last backup.
    std::wstring ludusaviPaneLabel(const Game& game) const;
    // Folders of saves the player gave a game (save-folders.tsv): they win over what Ludusavi's data set or the
    // emulator says. For a PC game they are an own game in Ludusavi's settings (ludusavi::withCustomGame).
    std::map<std::string, std::vector<std::filesystem::path>> save_folders_;
    const std::vector<std::filesystem::path>* saveFolders(const std::string& key) const; // Null: none.
    void saveFoldersChanged(const Game& game);
    void saveAddFolder(const std::string& key);
    // A backup by itself after (and before) this game: its own switch, else as Zapisy says.
    bool saveAutomatic(const Game& game, bool globally) const;
    void saveToggleAutomatic(const Game& game);
    bool saveSwitchShown(const Game& game) const;
    // The first backup of a PC game waits for the player's yes to what Ludusavi took it for.
    bool saveConfirmed(const Game& game) const;
    ludusavi::Query saveLudusaviQuery(const Game& game) const;
    std::filesystem::path saveWinePrefix(const Game& game) const;
    void saveCheck(const Game& game); // Asks Ludusavi: its title, a preview of the backup (saves_.check).
    std::set<std::string> save_asked_; // Told once per run that a backup waits for that yes.
    Game restore_game_;
    // Cloud saves of GOG and Epic games (src/app/cloud_saves.cpp): synced before a start, which waits for them, and after the game.
    struct StoreCloud {
        std::string account;
        bool running = false;
        std::shared_ptr<std::atomic_bool> stop;
        cloud_saves::Outcome outcome = cloud_saves::Outcome::synced;
        uint64_t at = 0;
        int64_t cloud_time = 0, local_time = 0;
        std::string revision;
        std::vector<std::function<void(Launcher&, const cloud_saves::Result&)>> then;
    };
    std::map<std::string, StoreCloud> store_cloud_; // By game key, this run's.
    std::string store_cloud_wait_, store_cloud_pass_; // The game whose start waits; the one let through now.
    Game store_cloud_game_; // The conflict asked about.
    bool store_cloud_launch_ = false, store_cloud_via_steam_ = false;
    bool storeCloudGame(const Game& game) const;
    bool storeCloudWanted(const Game& game) const;
    void storeCloudRun(const Game& game, cloud_saves::Side side, std::shared_ptr<std::atomic_bool> stop, std::function<void(Launcher&, const cloud_saves::Result&)> done);
    // Tests answer without a network.
    std::function<void(Launcher&, const Game&, cloud_saves::Side, std::shared_ptr<std::atomic_bool>, std::function<void(Launcher&, const cloud_saves::Result&)>)> store_cloud_run_ =
#ifdef LAUNCHME_UI_TEST
        [](Launcher& app, const Game&, cloud_saves::Side, std::shared_ptr<std::atomic_bool>, std::function<void(Launcher&, const cloud_saves::Result&)> done) { done(app, {cloud_saves::Outcome::unsupported}); };
#else
        [](Launcher& app, const Game& game, cloud_saves::Side side, std::shared_ptr<std::atomic_bool> stop, std::function<void(Launcher&, const cloud_saves::Result&)> done) {
            app.storeCloudRun(game, side, std::move(stop), std::move(done));
        };
#endif
    void storeCloudSync(const Game& game, cloud_saves::Side side, std::function<void(Launcher&, const cloud_saves::Result&)> then);
    bool storeCloudBefore(const Game& game, bool via_steam);
    void storeCloudLaunch(const Game& game, bool via_steam);
    void storeCloudFailed(const Game& game, const cloud_saves::Result& result);
    void storeCloudAfter(const Game& game);
    void askStoreCloud(const Game& game, bool launch, bool via_steam);
    void storeCloudAnswer(int choice);
    std::array<std::wstring, 2> storeCloudDates() const;
    std::wstring storeCloudLabel(const Game& game) const;
    void storeCloudActivate(const Game& game);
    // Zapisy (src/app/save_center.cpp, save_center_rows.cpp): Settings' category of every backup.
    struct SaveStatus {
        int ludusavi = 0, own = 0;   // Backups in Ludusavi, in Launchme.
        uint64_t last = 0;           // The newest one's Unix seconds.
        bool steam_cloud = false, aurelia = false, store_cloud = false;
        std::wstring ludusavi_title;
    };
    launcher_state::SaveCenterState saves_;
    bool savesPage() const;
    void saveCenterLoad(bool force);
    std::vector<settings_ui::Row> saveCenterRows();
    void attachSettingsHero(); // settings_hero.cpp
    void soundHero(settings_ui::Hero& hero) const;
    void padHero(settings_ui::Hero& hero) const;
    void savesHero(settings_ui::Hero& hero) const;
    void emulationHero(settings_ui::Hero& hero) const;
    void phoneHero(settings_ui::Hero& hero) const; // phone.cpp
    bool saveCenterActivate(const settings_ui::Row& row);
    bool saveCenterChoose(const settings_ui::Row& row);
    const Game* saveGame(const std::string& key) const;
    std::optional<emulator_saves::GameQuery> saveQuery(const Game& game) const;
    // Launchme copies its saves itself: an emulated game, and on macOS a Switch game built by nxnative.
    bool ownSaves(const Game& game) const;
    std::filesystem::path nxnativeSaves(const Game& game) const; // Empty: not such a game.
    std::wstring saveLudusaviTitle(const Game& game) const;
    SaveStatus saveStatus(const Game& game) const;
    std::wstring saveStatusText(const SaveStatus& status) const;
    std::vector<const Game*> saveListGames() const;
    void saveGameLocate(const Game& game);
    void saveTitleSearch(const std::string& key, const std::wstring& text); // Nazwa w Ludusavi: its titles like `text`.
    void emulatorSaves(const std::wstring& id, bool restore, const std::wstring& backup);
    void saveOpenFolder(const std::filesystem::path& path);
    static std::string saveEntryKey(char kind, const std::string& owner, const std::wstring& name);
public:
    void openSaveCenter(const Game* game); // Zapisy, on the game's page when one is given.
private:
    // Skróty (src/app/game_links.cpp): the game's shortcut on the desktop, in the Start menu (Linux:
    // the applications menu) and in Steam. Each starts the game through Launchme, with its launch
    // options.
    enum class ShortcutPlace { desktop, menu, steam };
    void openGameShortcuts(const Game& game); // Tryb TV: Details "…" → Skróty, a Settings page.
    Game shortcuts_game_;                     // The game of that page (Page::game_shortcuts).
    bool shortcutAvailable(const Game& game, ShortcutPlace place) const;
    bool shortcutAvailableAnywhere(ShortcutPlace place) const; // The place exists here (Steam: installed).
    struct ShortcutPlaceState { uint64_t checked = 0; bool available = false; };
    mutable std::array<ShortcutPlaceState, 3> shortcut_places_{};
    bool hasShortcut(const Game& game, ShortcutPlace place) const;
    void setShortcut(const Game& game, ShortcutPlace place, bool add);
    const wchar_t* shortcutPlaceName(ShortcutPlace place) const;
    std::wstring shortcutLabel(ShortcutPlace place) const;
    // What shortcuts start: launchme.exe; Linux: the helper script that execs the current Launchme
    // (written when `create`).
    std::filesystem::path shortcutProgram(bool create) const;
    // The game's icon for its shortcuts: its own .exe (Windows), else its cover on a square canvas
    // (.ico on Windows, PNG on Linux) in <data>/shortcut-icons; empty for none.
    std::filesystem::path shortcutIcon(const Game& game) const;
    GameAction directShortcut(const Game& game) const; // Empty: only Launchme can start it.
    game_shortcuts::Shortcut shortcutOf(const Game& game);
    void refreshShortcuts();
    // Dodaj do Steam: Launchme's shortcut of the game in Steam (it starts the game through Launchme,
    // with its options, and lasts as long as the game); its appid, 0 when the game has none.
    uint32_t steamShortcut(const Game& game) const;
    bool setSteamShortcut(const Game& game, bool add, bool notify = true);
    void addShortcutsForAll(ShortcutPlace place); // Every installed game of the library (Steam, the menu).
    void removeShortcuts(const Game& game);       // Its shortcuts go with a game removed from the library.
    // query: a plugin page's search text (params.query). background: the page's periodic refresh,
    // which neither blocks nor outlives a command picked meanwhile.
    void pluginAction(const plugins::Action& action, const Game& game = {}, bool refresh = false,
                      const std::wstring* query = nullptr, bool background = false);
    std::vector<plugins::Action> pluginContext(const Game& game) const;
    // Opcje uruchamiania → Uruchamianie: the launch provider chosen for a game (settings_.plugin_launch),
    // when its plugin is still enabled and matches the game. pluginLaunch starts the game through it and
    // lets the activity watch follow the real process; onPluginLaunch handles the provider's reply.
    std::optional<plugins::Action> selectedLaunchProvider(const Game& game) const;
    void pluginLaunch(const Game& game, const plugins::Action& provider);
    void onPluginLaunch(const PluginsMessage& message);
    void refreshPluginContributions();
    void refreshPluginLibraries();
    void pollPluginLibraries();
    void refreshPluginWidgets(bool active_only = false);
    void openPluginPage(const std::string& owner, const json::Value& page, bool drawer = false, bool refreshed = false);
    // The same for a page already built (the Stores' built-in tabs).
    void showPluginPage(const std::string& owner, plugin_ui::Page page, bool drawer, bool refreshed);
    void pluginPageMove(int direction);
    void pluginPageSide(int direction);
    void pluginPageAccept();
    void pluginPageCommand(const std::string& command, const std::wstring* query = nullptr, const Game* game = nullptr); // game: the row's own (SDK 3).
    bool pluginPageBack();
    void pluginPageType(wchar_t character);
    void pluginPageErase();
    // A row of stars (SDK 5): pressed and dragged with the mouse, half a star a step on the pad; sent when let go or accepted.
    bool plugin_rating_drag_ = false;
    int plugin_rating_before_ = 0;
    int pluginRatingRow() const { // The focused one; -1: none.
        const int row = plugin_page_.focus;
        return screen_ == ScreenMode::plugin_page && row >= 0 && row < static_cast<int>(plugin_page_.rows.size()) && plugin_page_.rows[static_cast<size_t>(row)].rating >= 0 ? row : -1;
    }
    bool pluginRatingPress(float x, float y);
    void pluginRatingDrag(float x);
    void pluginRatingRelease(bool cancelled);
    void pluginRatingSend();
    void pollPluginPageRefresh();
    void pollPluginDownloads();
    void downloadQueued(const std::wstring& title);
    void downloadFinished(const std::wstring& title, const Game* game = nullptr);
    void receivePluginDownloads(const std::string& owner, const json::Value& response);
    bool registerPluginGame(const plugins::RegisteredGame& info, bool notify);
    void openPluginSettings(const std::string& plugin_id);
    bool refreshPluginPage(bool background);
    void pluginPageClick(float x, float y);
    void requestPluginPageArt();
    json::Value pluginLibrary(int sdk) const;
    bool storeEnabled() const;
    void initializeArtworkBrowser();
    void openArtworkBrowser(const Game& game, std::optional<ArtworkKind> initial = std::nullopt, std::string tile_key = {});
    void closeArtworkBrowser();
    // A game that is gone (account change, removed folder or entry, excluded from Steam): the
    // artwork browser, then the crop editor showing it close.
    void closeEditorsFor(const std::function<bool(const Game&)>& gone);
    void loadArtworkPage();
    ArtworkBrowserJob artworkListJob() const;
    void moreArtwork();                 // The source's next page under the pictures, when there is one.
    void addArtworkPage(ArtworkBrowserMessage& message);
    void loadRecentWallpapers();        // Tapeta → Ostatnie.
    void useWallpaper(bool video, const std::filesystem::path& file, uint32_t id, const std::wstring& title);
    void pruneWallpapers();             // The stored files no wallpaper, saved look or person uses any more.
    // Zmień grafikę: the art in use for the type in view (from memory, else the disk cache), shown first at once.
    bool artworkInUse(GridAsset& asset, std::vector<uint8_t>& bytes);
    void requestArtworkThumbnails();
    void artworkClick(float x, float y, bool double_click);
    // "Z dysku…": the type panel, then an image file applied like a SteamGridDB pick.
    void openLocalArtwork();
    void openArtworkCrop(); // "Kadruj" beside the artwork browser's "Szukaj" (covers and backgrounds).
    void cycleArtworkProvider(); // "Źródło": SteamGridDB → ScreenScraper → ES-DE (emulated shortcuts).
    void openArtworkProviders();          // Tryb TV: "Źródło"'s list, right of the search field.
    void chooseArtworkProvider(int index); // Its row picked (artwork_ui::providers order); closes the list.
    void closeLocalArtwork();
    void refreshArtworkSet();
    void pickLocalArtwork();
    void applyLocalArtwork(const std::filesystem::path& picked);
    void leaveArtworkSearch(); // Field → types; an unsearched edit gets the gallery back.
    void searchArtwork();
    void editArtworkQuery();
    // The "Źródło" list of the game (Media i dane → Źródła grafik) or of the wallpaper type in view.
    std::vector<ArtworkProvider> artworkChoices(const artwork_ui::State& state) const;
    void showArtworkCategory(int category);
    // Interfejs → Tapeta (src/app/wallpaper.cpp): the picker (the artwork browser's wallpaper mode),
    // "Z dysku…" there, the chosen wallpaper applied, a video's frames and the picker's preview.
    void openWallpaperBrowser();
    void pickLocalWallpaper();
    void applyWallpaper();
    void stopWallpaperVideo(bool preview = false);
    size_t artworkMotionIndex() const;
    void showWallpaperPreview(const std::filesystem::path& file, double volume = 0.0, uint32_t asset_id = 0);
    void stopWallpaperPreview();
    void syncArtworkPreview();
    void tickWallpaper(bool& needs_paint);
    std::wstring wallpaperLabel() const;
    std::wstring wallpaperDescription() const;
    struct WallpaperPlayback {
        VideoPlayer player;
        void* device = nullptr;
        uint64_t generation = 0;
        std::filesystem::path playing, failed;
    } wallpaper_background_, wallpaper_tile_;
    std::vector<uint8_t> wallpaper_frame_;
    double wallpaper_preview_volume_ = 0.0;
    // Interfejs → Start → Wideo startowe (src/app/boot_video.cpp): startup video from SteamDeckRepo / disk.
    void openBootVideoBrowser();
    void pickLocalBootVideo();
    void clearBootVideo();
    void prepareBootVideo();
    void prepareSolids();
    bool showcaseDue() const;
    void previewBootVideo();
    void cancelBootVideo();
    void finishBootVideo();
    void tickBootVideo(float dt, bool& needs_paint);
    bool hasStoredBootVideos() const;
    double bootVideoVolume() const;
    std::filesystem::path chooseBootVideoFile() const;
    std::wstring bootVideoLabel(bool compact = false) const;
    std::wstring bootVideoDescription() const;
    VideoPlayer boot_video_player_;
    std::vector<uint8_t> boot_video_frame_;
    std::filesystem::path boot_video_pending_;
    bool boot_video_playing_ = false;
    bool boot_video_from_preview_ = false;
    float boot_video_alpha_ = 0.0f;
    std::chrono::steady_clock::time_point boot_video_started_{};
    // Interfejs / Emulacja → Intro startowe emulacji (src/app/emulation_intro.cpp): console boot video
    // played fullscreen and topmost while an emulated game starts in the background.
    std::vector<std::filesystem::path> emulationIntroRoots() const;
    std::filesystem::path findEmulationIntro(const Game& game) const;
    bool startEmulationIntro(const Game& game, const std::filesystem::path& file);
    void stopEmulationIntro();
    void endEmulationIntro(bool focus_game);
    void enterEmulationIntroTopmost();
    void expandEmulationIntroFullscreen();
    void leaveEmulationIntroTopmost(bool yield_to_game = false);
    void onEmulationIntroFocusProcesses(const std::vector<GameProcess>& processes);
    void tickEmulationIntro(std::chrono::steady_clock::time_point now, float dt, bool& needs_paint);
    std::function<std::vector<std::filesystem::path>()> emulation_intro_roots_;
    std::function<bool(const std::filesystem::path&)> emulation_intro_open_;
    std::function<void(bool)> emulation_intro_topmost_hook_;
    VideoPlayer emulation_intro_player_;
    std::vector<uint8_t> emulation_intro_frame_;
    bool emulation_intro_active_ = false;
    bool emulation_intro_lead_in_ = false;
    bool emulation_intro_video_ended_ = false;
    bool emulation_intro_emulator_ready_ = false;
    bool emulation_intro_topmost_ = false;
    bool emulation_intro_expanded_ = false;
    float emulation_intro_alpha_ = 0.0f;
    std::array<float, 3> emulation_intro_color_{0.0f, 0.0f, 0.0f};
    std::string emulation_intro_key_;
    std::filesystem::path emulation_intro_file_;
    std::vector<GameProcess> emulation_intro_focus_processes_;
    HWND emulation_intro_target_hwnd_ = nullptr;
    std::chrono::steady_clock::time_point emulation_intro_started_{};
    std::chrono::steady_clock::time_point emulation_intro_video_ended_at_{};
    std::array<bool, 3> emulation_intro_prev_keys_{};
    // Animated SteamGridDB picks (src/app/animated_art.cpp): the card with the focus (in the desktop
    // window the one under the pointer first) plays its animated cover, poster or background after
    // a short rest; the still comes back when the focus leaves.
    void tickAnimatedArt(bool& needs_paint);
    void stopAnimatedArt();
    void forgetAnimatedArt(const std::string& key); // A pick changed: its animations are looked up again.
    const std::filesystem::path& animatedArtFile(const Game& game, ArtworkKind kind);
    struct AnimatedArtPlay {
        ArtworkKind kind = ArtworkKind::cover;
        ImageBytes still; // The picture its frames stand in for (art_'s bytes of that type).
        animated_image::Player player;
        std::vector<uint8_t> frame;
    };
    std::vector<std::unique_ptr<AnimatedArtPlay>> animated_art_plays_;
    std::unordered_map<std::string, std::array<std::filesystem::path, 6>> animated_art_files_; // By game key, per ArtworkKind.
    std::vector<ArtworkKind> animated_art_failed_; // Of the card in focus: files that would not play.
    // A disengaged value follows keyboard/pad focus. SIZE_MAX is a pointer outside the tiles.
    std::optional<size_t> art_pointer_card_;
    size_t animated_art_index_ = SIZE_MAX;
    std::string animated_art_key_;
    std::chrono::steady_clock::time_point animated_art_since_{};
    std::filesystem::path wallpaper_preview_;
    uint32_t wallpaper_preview_id_ = 0;
    uint32_t wallpaper_preview_active_id_ = 0;
    // 0.4.9's settings rows (src/app/settings_extras.cpp); false: not theirs.
    bool settingsExtraToggle(const settings_ui::Row& row);
    // Tryb gry (suspended_games.cpp): suspended games' memory, the game under the overlay, Guide outside games.
    std::vector<settings_ui::Row> quickResumeRows() const;
    bool gamingSettingActivate(const settings_ui::Row& row);
    std::vector<std::vector<GameProcess>> suspendedGames() const;
    void moveSuspendedToDisk();
    void noteFrozenDevicesChanged();
    void tickFrozenMemory();
    std::vector<std::pair<std::wstring, std::wstring>> startupMonitorChoices() const;
    void applyStartupMonitor();
    HMONITOR preferredStartupMonitor() const;
    void warnCardFull();
    void measureGames(const std::vector<Game>& games);
    std::wstring gameMemoryText(const std::string& key) const;
    bool warnSuspendedLost(power_menu::Item item);
    void pauseUnderOverlay(const GameWindow& target);
    bool settingsExtraChoose(const settings_ui::Row& row);
    bool settingsExtraActivate(const settings_ui::Row& row);
    // Wszystkie gry, and with Kafle Wszystkie, Glance… Glance, Towarzyszka (and Dodaj grę) for the first row.
    std::vector<Game> homeSpecialTiles() const;
    // PSfive → Szczegóły pod rzędem (src/app/psfive_details.cpp): -1 hidden; else the focused
    // section (0 information, 1 screenshots, 2 similar games).
    bool psfiveDetailsShown() const;
    void psfiveOpenDetails();
    void psfiveCloseDetails(bool to_buttons);
    void psfiveDetailsBack();
    void psfiveLoadDetails(const Game& game);
    void psfiveShotsArrived(uint32_t generation, std::vector<std::wstring> fulls, std::vector<std::vector<uint8_t>> pictures);
    void psfiveViewShot();
    void psfiveDetailsVertical(int amount);
    void psfiveDetailsHorizontal(int amount);
    void psfiveDetailsAccept();
    bool psfiveDetailsClick(float x, float y);
    void tickPsfiveDetails(float dt, bool& needs_paint);
    // The hub (psfive_layout::hub_lift): 0 the row, 1 the focus on "Graj" / "…" or the details.
    bool psfiveHubWanted() const;
    float psfiveRaise() const; // How far the logo and buttons stand over their place now (hub and details), pixels.
    float psfiveDetailsLeft() const; // The sheet's margin: the focused tile's (psfive_layout::anchorX).
    float psfive_hub_ = 0, psfive_corner_ = 0; // Clamped 0..1 values of the springs below (psfive_layout::hubEase).
    Spring psfive_hub_motion_, psfive_corner_motion_;
    int psfive_details_ = -1;
    float psfive_details_progress_ = 0, psfive_details_scroll_ = 0;
    Spring psfive_details_motion_;     // Critically damped spring for the sheet's rise (no double easing).
    std::vector<psfive_details::Card> psfiveCards();
    std::pair<uint32_t, uint32_t> psfiveAchievements(); // Unlocked, total (0: none known). // The game's activity cards (psfive_details_layout.hpp).
    size_t psfive_card_ = 0;           // The focused activity card.
    bool psfive_text_view_ = false;    // Its Opis card opened: the whole description over the screen.
    int psfive_card_modal_ = 0;        // 0 none, 1 description, 2 playtime, 3 facts (unified glass modal).
    float psfive_modal_scroll_ = 0;    // Vertical scroll inside open Opis / Informacje modal.
    bool details_text_view_ = false;   // Szczegóły: the Opis card opened, the same way.
    int details_card_modal_ = 0;       // Szczegóły: 0 none, 1 description, 2 playtime, 3 facts (unified glass modal).
    int detail_hover_ = -3;            // Szczegóły: action under the pointer (-3 none).
    Spring details_focus_radius_{20.0f}; // Szczegóły: morphed corner radius for details_glide_.
    int psfive_details_hover_section_ = -1, psfive_details_hover_index_ = -1; // Pointer hover over PSfive details.
    Spring psfive_page_motion_;        // The page's scroll between sections (psfive_details::sectionScroll).
    float psfive_similar_up_ = 0; // psfive_details::similarShift: no screenshots, the similar games in their place.
    size_t psfive_shot_ = 0, psfive_similar_ = 0;
    bool psfive_shot_view_ = false, psfive_shots_loading_ = false;
    bool psfive_shots_failed_ = false; // Some did not come: asked again with the next opening of the game.
    std::string psfive_details_key_;
    uint32_t psfive_details_generation_ = 0;
    std::vector<std::wstring> psfive_shot_full_urls_; // "<cache file>|<URL>" of each shown screenshot's full picture.
    std::vector<Game> psfive_similar_games_;
    std::array<bool, 10> psfive_similar_bound_{};
    bool psfive_focus_glide_ = false;              // The strips' focus frame, gliding (tickPsfiveDetails).
    std::array<float, 4> psfive_focus_box_{};
    SpringBox psfive_focus_spring_;                // Real spring physics (respects settings_.focus_spring).
    Spring psfive_focus_radius_{20.0f};            // Morphed corner radius between cards (20), shots (14), similar tiles.
    float psfive_shots_scroll_ = 0, psfive_similar_scroll_ = 0; // The strips' slide, in pixels (eased like tiles).
    void openStore();
    void searchStore();
    void openDetails(const Game& game);
    void requestDetails();
    void suspendDetails();
    void catalogAction(const Game& game);
    context_menu::Rows menuRows() const;
    void setLessMotion(bool on);
    void openMenuGroup(int group); // The menu's submenu (context_menu::opens).
    bool closeMenuGroup();         // Back to the menu, on the submenu's row; false: none open.
    context_menu::Rows gameMenuRows() const; // Whoever is playing.
    // Experimental quick resume (src/app/quick_resume.cpp).
    SessionState sessionState(const Game& game) const;
    bool gameInUse(const Game& game) const;
    void finishPlayedGame(const Game& game, uint64_t played_ms);
    void forgetClosedGame(const std::string& key, const Game& game, std::wstring_view reason);
    bool anyActiveSession() const;
    struct BlockingGame { std::string key; Game game; std::wstring name; bool frozen = false; };
    enum class BlockedAction { update, steam_install, steam_switch };
    // Every game seen running or suspended (steam_only: Steam games or shortcuts).
    std::vector<BlockingGame> blockingGames(bool steam_only = false) const;
    // The name of a game seen running or suspended (steam_only: a Steam game or shortcut), if any.
    std::optional<std::wstring> blockingGame(bool steam_only = false) const;
    // Ask the user to close or exclude blocking games before continuing an update or Steam restart.
    void askCloseBlockingGames(BlockedAction action, const Game& switch_game = {});
    // A tile stands for the game `key` (itself, or the version group it was launched from).
    bool sameTile(const Game& tile, const std::string& key) const;
    // The running, starting or suspended session of a tile's game, if any.
    const GameSession* tileSession(const Game& tile) const;
    // A game was started or switched to: Home, its tile at the front of Recent takes the focus.
    void focusPlayedGame(const std::string& key);
    void trackSession(const std::string& key, const Game& game, std::vector<GameProcess> processes, std::shared_ptr<void> job = {});
    Game trackedGame(const std::string& key) const;
    std::shared_ptr<void> trackedJob(const std::string& key) const;
    std::vector<GameProcess> sessionProcesses(const std::string& key, const Game& game) const;
    bool freezeGame(const std::string& key, bool notify);
    void freezeOthers(const std::string& except);
    void resumeGame(const Game& game);
    void closeGame(const Game& game);
    bool switchToGame(const Game& game);
    // An optional pending suspension is journaled before touching its processes.
    bool persistFrozenGames(const FrozenGame* pending = nullptr);
    void restoreFrozenGames();
    void exitPromptMove(int amount);
    void exitPromptAccept();
    void exitPromptClick(float x, float y);
    std::filesystem::path quickResumeFile() const;
    Game installedCatalogGame(const Game& game) const;
    std::wstring actionLabel(const Game& game) const;
    bool actionEnabled(const Game& game) const;
    // "Otwórz folder" in details: install directory of an installed game (no disk access).
    std::filesystem::path gameFolder(const Game& game) const;
    int lastDetailAction() const;
    int closeDetailAction() const; // ✕ Zamknij grę beside Wróć; -2 while the game does not run.
    int cloudDetailAction() const; // The cloud icon after "…" (games Aurelia manages); -2 without.
    details_layout::Actions detailsActions() const; // What the details screen shows (ui/game_details_layout.hpp).
    // Szczegóły → Zrzuty ekranu i podobne gry (src/app/details_media.cpp): the strips under the cards.
    bool detailsMedia() const;
    bool detailsMediaReady() const; // On, and PSfive's loader holds this game's.
    bool detailsMediaFocused() const;
    details_layout::Layout detailsLayout() const; // With the page's scroll.
    void detailsMediaActions(details_layout::Actions& actions) const;
    void detailsMediaOpened();
    bool detailsMediaAccept();
    bool detailsMediaBack();
    bool detailsMediaWheel(int amount);
    void detailsCloseShot();
    void detailsShotStep(int amount);
    void bindSimilarCovers(bool& needs_paint);
    void tickDetailsMedia(float dt, bool& needs_paint);
    float details_scroll_ = 0; // Szczegóły moved up to the strips (details_layout::Layout::scroll).
    // The games a typed text finds (src/app/smart_search.cpp).
    struct FoundGames {
        std::vector<const Game*> games; // The nearest first, at most as many as asked for.
        size_t total = 0;
        std::unordered_map<std::string, game_index::Reason> reasons; // Those whose title does not say why, by key.
        std::unordered_set<std::string> similar;                     // Titles typed with mistakes.
    };
    FoundGames findGames(const std::wstring& typed, std::span<const Game> games, const std::function<bool(const Game&)>& offered, size_t most, bool recent_first = false) const;
    std::unordered_map<std::string, game_index::Reason> searchReasons(const std::wstring& typed) const;
    void keepFound(std::vector<Game>& games, const std::wstring& typed) const;
    std::wstring searchNote(const Game& game) const;
    void updateSearch(bool typed = false); // typed: only the text changed, not the library.
    void releaseSearch();
    void buildShelves();
    void buildSettingsRows();
    void settingsAppearanceRows();
    void hudSettingsRows(); // settings_rows_hud.cpp
    // Notification Center & Do Not Disturb (src/app/notifications.cpp).
    void recordNotification(NotificationKind kind, const std::wstring& title, const std::wstring& subtitle, bool muted_by_dnd = false, NoticeTarget target = {});
    void notificationsActivateRow();
    void recordAchievementNotification(const std::wstring& title, const std::wstring& subtitle, bool rare, bool muted_by_dnd = false);
    void toggleNotificationsDnd();
    void clearNotificationHistory();
    void notificationsEnsureVisible();
    void notificationsActivateHeader(int button);
    void notificationsKey(WPARAM key, bool repeated);
    notifications_ui::Layout notificationsLayout() const;
    void notificationsClick(float x, float y);
    bool notificationsHover(float x, float y);
    std::string settingsPage() const; // Category and open sub-page; equal pages keep the focused row.
    // Settings → Dźwięk / Kontrolery read the device service while shown (settings_devices.cpp).
    std::optional<devices::Panel> settingsDevicePanel() const;
    void syncSettingsDevices();
    void pollSettingsDevices();
    bool settingsTileActivate(const settings_ui::Row& row);
    void settingsPickSource(const settings_ui::Row& row, int choice);
    void settingsChoose(const settings_ui::Row& row); // A choice row's picked option (settingsActivate).
    void settingsToggle(const settings_ui::Row& row); // A switch row; saves and repaints itself.
    bool settingsResetRow(const settings_ui::Row& row); // Its badge button (Row::reset): back to the default.
    bool clearRemovals();
public:
    void recentSearchDelete() { if (recentSearchFocused()) askForgetSearch(); } // Delete on Szukaj gier's recent list.
    bool settingsResetFocused(); // Delete or the pad's Y on the focused row; false when it has no reset.
private:
    // A text row (settings_text.cpp): the first Enter edits `current`, the next trims spaces and
    // quotes (unless !unquote) and hands it to `commit`; true closes the field and saves Settings,
    // false keeps it open (commit showed the error).
    void settingsTextRow(std::wstring current, const std::function<bool(const std::wstring&)>& commit, bool unquote = true);
    // Opens a page of the current category from the focused row (settings_ui::State::open); Back
    // returns to that row.
    void openSettingsPage(settings_ui::Page page, std::string key = {}, int value = 0);
    // Back from the innermost page to the row it was opened from.
    void closeSettingsPage();
    std::wstring settingsPageTitle() const; // The open page's heading; empty on a category's list.
    std::wstring settingsPageTitle(const settings_ui::PageFrame* frame) const;
    std::wstring settingsParentTitle() const; // The page under it; empty: the category.
    // Focuses the row `id` (and `key`) of the current category, opening the page it is on; false: none.
    bool revealSetting(settings_ui::Id id, const std::string& key = {});
    // Search in Settings (src/app/settings_search.cpp): every setting of every category (and of the pages behind
    // their tiles) is indexed when the search opens; the page lists the ones that match the typed words.
    struct SettingsHit {
        int category = 0;
        int studio_tab = -1;
        settings_ui::Id studio_row = settings_ui::Id::theme_studio;
        std::optional<GameSource> platform;
        std::vector<settings_ui::Page> path; // The tiles opened on the way.
        settings_ui::Id id = settings_ui::Id::font;
        std::string key, plugin_setting;
        std::wstring title, description, where, value;
    };
    std::vector<SettingsHit> settings_hits_;
    struct SettingsSearchReturn {
        settings_ui::State state;
        std::wstring query;
        SettingsHit hit;
        float scroll;
        size_t caret;
        bool desktop, expanded, bnet;
        std::string destination;
    };
    std::optional<SettingsSearchReturn> settings_search_return_;
    bool restoreSettingsSearch();
    // Szukaj in the TV mode (src/app/finder.cpp).
    finder::Layout finderLayout() const;
    float finderAspect() const; // Of the games' pictures.
    // Szczegóły w oknie (src/ui/details_modal.hpp): the page's canvas, and a point of the screen on it.
    bool detailsWindow() const;
    Viewport detailsView() const;
    std::pair<float, float> detailsPoint(float x, float y) const;
    const desktop_ui::QuickItem* finderItem() const; // The focused row, when it is not a game.
    bool finderActions() const;                      // The focus is on what can be done with it.
    void finderOpened();
    std::vector<desktop_ui::QuickItem> finderItems(const std::wstring& typed, bool alike);
    std::vector<std::pair<size_t, const SettingsHit*>> quickSettings(const std::wstring& typed, size_t most);
    void finderBuild();
    void finderFocus(int row, bool sound);
    void finderFollowCard();
    std::vector<finder::Act> finderActionList() const;
    void finderMove(int amount);
    void finderSide(int amount);
    void finderGroup(int group);
    bool finderAccept();
    void finderAct(finder::Act act);
    void finderRun(const desktop_ui::QuickItem& item);
    bool finderClick(float x, float y, bool double_click);
    bool finderHit(float x, float y) const;
    void finderWheel(int amount);
    bool tickFinder(float dt);
    std::pair<size_t, size_t> finderCards() const;
    void finderTarget(size_t card, float& x, float& y, float& size, float& aspect) const;
    void finderContext(ViewContext& context);
    std::pair<size_t, size_t> gridCards() const; // The cards a grid screen shows now.
    std::pair<size_t, size_t> cardSpan() const;
    struct CardsInstalling { ULONGLONG next = 0; size_t cards = 0; bool moving = false, waiting = false; } cards_installing_;
    const CardsInstalling& cardsInstalling();
    std::wstring settings_search_query_;
    bool desktop_settings_search_focus_ = false;
    size_t desktop_settings_search_caret_ = 0;
    int settings_flash_row_ = -1;
    std::string settings_flash_page_;
    std::chrono::steady_clock::time_point settings_flash_until_{};
    float settingsFlashLevel(std::chrono::steady_clock::time_point now) const;
    bool desktopSearchesSettings() const;
    bool desktopSettingsSearchActive() const;
    bool desktopSettingsSearchFocused() const;
    void desktopSettingsSearchFocus(bool on);
    void desktopSettingsSearchClear(bool unfocus = false);
    void desktopSettingsSearchChanged();
    void buildSettingsSearchIndex();
    void settingsSearchRows(const std::function<void(settings_ui::Row)>& add, bool include_field = true);
    // Biblioteka → Ekran główny i kolekcje (src/app/home_rows.cpp): every row the home screen can have
    // (the fixed ones, then the collections), whether it is on the home screen and a tab of Wszystkie gry.
    struct HomeRowEntry {
        std::string id; // Its category's id ("recent", "pc-platforms", a collection's id...).
        std::wstring title;
        const SteamCollection* collection = nullptr;
        size_t games = 0;
    };
    std::vector<HomeRowEntry> homeRowEntries() const;
    const SteamCollection* homeRowCollection(const std::string& id) const;
    // Shown at all ("Emulacja", the studios, the Steam rows): the switch the rest of the launcher reads.
    const bool* homeRowMaster(const std::string& id) const;
    bool homeRowHasTab(const std::string& id) const { return id != "pc-platforms" && id != "emulation" && id != "launchers"; }
    bool homeRowOnHome(const std::string& id) const;
    bool homeRowTab(const std::string& id) const;
    std::wstring homeRowPlace(const std::string& id) const; // "Wszędzie", "Ekran główny", "Zakładka", "Ukryty".
    void setHomeRow(const std::string& id, bool home, bool tab);
    void toggleHomeRow(const std::string& id, bool tab);
    bool moveHomeRow(const std::string& id, int amount);
    bool homeRowMovable(const std::string& id) const; // Every row but Ostatnio grane.
    void homeRowsSettingsRows(const std::function<void(settings_ui::Row)>& add);
    void homeRowSettingsRows(const std::string& id, const std::function<void(settings_ui::Row)>& add);
    bool homeRowActivate(const settings_ui::Row& row);
    std::wstring homeRowTitle(const std::string& id) const;
    // A collection's games or its new name in the collection dialog, Back returning to Settings.
    void openCollectionPage(const std::string& id, bool rename);
    std::string home_row_confirm_; // Przywróć przypisania Steam: the second press does it.
    // Ekran główny i kolekcje → Kolejność: the collection lifted on the list; ↑↓ carry it, Enter, Back or a click put it down.
    std::string home_row_moving_;
    bool homeRowMoving(); // Also drops a lift the list is no longer open for.
    // A held A / Enter on a row of the list lifts it (enter_hold_seconds); let go sooner, it opens the row's page.
    bool settings_hold_ = false;
    std::chrono::steady_clock::time_point settings_hold_started_{};
    bool homeRowHoldable() const;
    void beginSettingsHold();
    void tickSettingsHold(std::chrono::steady_clock::time_point now);
    void stopHomeRowMove();
    void liftHomeRow(std::string key);
    bool steam_rows_available_ = false; // buildShelves: Ostatnio zaktualizowane can be a row.
    std::vector<play_next::Pick> play_next_; // Zagraj w to: chosen on a worker for play_next_day_ (yyyymmdd).
    int play_next_day_ = 0;
    bool play_next_busy_ = false;
    uint64_t play_next_at_ = 0; // The next look (tick count).
    void settingsSearchEdited(); // The typed words changed: the list follows.
    void settingsSearchJump(size_t hit);
    void settingsJumpTo(SettingsHit hit);
    static int settingsHitMatch(const SettingsHit& hit, const std::vector<std::wstring>& words);
    static std::vector<std::wstring> settingsSearchWords(const std::wstring& query);
    std::vector<SettingsHit> quick_hits_; // Ctrl+K's own copy of the settings index, built on the first typed letter.
    void openSettingsCollections();
    // Bottom-right button hints (input_hints.cpp): for the screen and the last used input.
    void inputHints(ViewContext& context) const;
    HintDevice hintDevice() const; // Keys, or the last used pad's family (or the chosen symbols).
    void settingsClick(float x, float y);
    void settingsChanged(bool shelves = false);
    void settingsSetLevel(float level);
    void ensureSettingVisible();
    void settingsPreviewFocus();
    void setHomeLayout(int option);
    // Applies settings_.language to tr(); true when the UI language changed (callers rebuild shelves).
    bool applyLanguage();
    // Default layout with "Pionowe plakaty": the shown shelf holds games (stores and consoles keep
    // their square logo tiles), drawn as 2:3 posters.
    bool mistTop() const;
    bool shelfPosters() const; // Posters bind through bindLibraryPoster.
    float shelfScale() const; // The default home's tile size setting, 0.7..1.3.
    bool shelfSteamRow() const;             // Wygląd Steam on Ostatnio grane: carousel::steam_row.
    bool shelfWideCard(size_t index) const; // Its first tile, when a game: the wide capsule.
    void steamTarget(size_t index, const Viewport& view, float inset, float& x, float& y, float& size, float& aspect) const;
    // Default layout with "Kafel „Wszystkie” w rzędach": the shown game shelf starts with a
    // tile that opens its category's library (as on Flix).
    bool shelfAllTile() const;
    // Its picture: a 2x2 preview of the category's covers, or (posters) a random game's background.
    void bindShelfAllTile(size_t index, bool replace = false);
    // XMB home (src/app/xmb.cpp). cards_ = top-row tiles followed by the focused column's games.
    bool xmbActive() const;
    const std::vector<Game>* xmbColumn(const Game& tile) const;
    void buildXmbPcColumns(const std::vector<Game>& stores);
    static constexpr size_t xmb_pc_limit = 12;            // Games under a PC platform's XMB tile.
    static constexpr const char* xmb_see_all = "xmb:all"; // The source_id of its "Zobacz wszystkie" tile.
    std::string xmbKey(const Game& tile) const;
    void rebuildXmb(bool keep_top, bool preserve_background = true);
    void xmbFocus(size_t column, int row);
    void xmbFocusCard(size_t index);
    void xmbHorizontal(int amount);
    void xmbVertical(int amount, bool edge_menu = true);
    void xmbClick(size_t index, bool double_click);
    void xmbTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void bindXmbArt(size_t index, bool replace = false);
    void xmbRequestArt();
    void xmbBindThumbnails(size_t tile);
    // Flix home (src/app/flix.cpp). cards_ = every row's games, row after row (flix_rows_);
    // category_ follows the focused row, each category's `selected` is its row position.
    bool flixActive() const;
    void rebuildFlix(bool preserve_background = true);
    void flixFocus(size_t row, size_t column);
    void flixFocusCard(size_t index);
    void flixHorizontal(int amount);
    void flixVertical(int amount, bool edge_menu = true);
    void flixClick(size_t index, bool double_click);
    void flixTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    // The focused game of a poster row, rested on long enough (flix_layout::unfold_rest) with no
    // menu, drawer or dialog over the page: its tile unfolds into the wide card.
    bool flixUnfoldReady(std::chrono::steady_clock::time_point now) const;
    bool tickFlixUnfold(std::chrono::steady_clock::time_point now, float dt); // true while it moves.
    void flixRequestArt();
    // Binds the card's poster (landscape in the first row) from art_ or requests it;
    // `replace` rebinds when new bytes arrived for an already bound card.
    void bindFlixArt(size_t index, bool replace = false);
    // The game whose background a category's "Wszystkie" tile shows (null: none usable).
    const Game* flixBackdrop(size_t category);
    void flixFocusArt(); // Logo and background of the focused tile (a "Wszystkie" tile: its backdrop).
    // Metro home (src/app/metro.cpp). cards_ = every page's tiles, page after page (metro_pages_);
    // category_ follows the focused page, each category's `selected` is the tile on its page.
    bool metroActive() const;
    void rebuildMetro(bool preserve_background = true);
    void metroFocus(size_t index);
    // Arrows: the nearest tile that way; past a page edge the next/previous page.
    void metroMove(int dx, int dy, bool edge_menu = true);
    void metroClick(size_t index, bool double_click);
    bool metroActivate(); // Store/console shortcuts and "Wszystkie" tiles; false: the usual handling.
    void metroTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void bindMetroArt(size_t index, bool replace = false);
    void metroRequestArt();
    void metroArtArrived(const std::string& key, CoverMessage::Kind kind);
    const Game* metroInstallGame() const; // An active installation, else the newest installed game.
    void metroFocusTabs(bool focus);
    bool metroTabsFocused() const { return metroActive() && metro_tabs_; }
    // Metro / Flix "Pasek kategorii" (AppSettings::metro_category_tabs / flix_category_tabs), src/app/metro.cpp.
    bool homeTabsShown() const;
    bool psfiveStrip() const; // PSfive with "Pasek kategorii": the strip instead of its own tabs.
    std::vector<LibraryTab> homeTabs() const;
    int homeTabIndex() const;
    float homeTabsTaken() const;
    bool homeTabsClick(float x, float y);
    // The default shelves, XMB and Flix: LB/RB and Page Up/Down change the category (homePage).
    bool homeShoulderCategories() const {
        return screen_ == ScreenMode::shelves && !desktopActive() && !metroActive() && !psfiveActive() && !snitchActive();
    }
    // PSfive home (src/app/psfive.cpp): the default shelf (Recent: psfive_layout::row_games games,
    // then "Wszystkie gry") as one row of tiles at the top, the focused tile pinned to the fixed
    // left margin shared with the tabs. Enter/A or a click on a game moves the focus down to its buttons
    // ("Graj", "…" = the game menu); psfive_action_ is the focused button, -1 the tiles.
    bool psfiveActive() const;
    bool psfiveDropdown() const { return psfiveActive() && !mainTabs(); } // Its categories unfold from its own tab, not from the side.
    // The launcher started on PSfive: its first row plays the start-up intro (psfive_layout::intro),
    // unless Interfejs → Pojawianie się kafli is off.
    bool psfiveIntro() const {
        return psfive_intro_ && psfiveActive() && !cards_.empty() && settings_.tile_entrance != AppSettings::TileEntrance::none;
    }
    bool snitchActive() const;
    bool stripsActive() const; // src/app/strips.cpp
    bool showcaseActive() const; // Gablota, src/app/showcase.cpp
    void showcaseTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void showcaseCategory(int amount);
    int showcaseAction() const; // The focused button: 0 Graj, 1 "…".
    void showcaseVertical(int amount);
    void showcaseHorizontal(int amount);
    void showcaseButtons(int amount);
    bool showcaseAccept();
    bool showcaseClick(float x, float y, bool double_click);
    void showcaseContext(ViewContext& context) const;
    int showcaseDate(const Game& game) const;            // yyyymmdd; 0: not known.
    void showcaseSort(std::vector<Game>& games) const;   // By it; the home's own tiles stay in their places.
    bool showcaseByDate() const;
    std::wstring firstRowTitle() const;                                 // "Ostatnie" in the lists of rows; by date, as the row itself.
    void showcaseOrderRows(bool learn = true);                          // Every row, once they are built.
    // Its consoles in 3D: src/app/console_pack.cpp.
    bool consolePackPresent() const;
    void consolePackDownload();
    std::wstring consolePackCaption() const;             // The button's: its size, the progress or what went wrong.
    std::string_view showcaseConsole() const;            // The focused tile's model; empty: its logo is drawn.
    bool showcaseConsoleTurns() const;
    void requestConsoleModel();
    std::pair<std::wstring, int> showcaseOrigin() const; // The row's console and its date, when all its games are of one.
    bool bladesActive() const; // The Blades home (src/app/hub.cpp).
    struct Blade { std::string key; std::wstring title; size_t category = 0; bool parent = false; places::Page page = places::Page::home; }; // parent: the tiles a console's blade was opened from.
    std::vector<Blade> blades() const;
    std::vector<places::Page> bladePages() const;
    bool bladePageOpen() const { return blade_page_ != places::Page::home && bladesActive(); }
    std::vector<places::Tile> bladePageTiles(); // src/app/blade_pages.cpp
    bool setPlaces(std::vector<places::Tile> tiles);
    int bladeIndex() const;
    blade_layout::Layout bladeLayout() const;
    std::pair<size_t, size_t> hubVisible() const;
    bool placesFocused() const;
    void placeFocus(int index);
    bool hubHorizontal(int amount);
    void hubVertical(int amount);
    bool hubPage(int amount);
    void bladeOpen(int index);
    bool hubBack();
    bool hubClick(float x, float y);
    bool hubHover(float x, float y);
    bool tickBlades(float dt);
    void hubContext(ViewContext& context);
    bool refreshPlaces(bool now = false); // The first blade's tiles (src/app/places.cpp).
    void requestPlaceShot(bool scan = false); // scan: look the folders through also when no screen shows the shot.
    void placeRun(const places::Tile& tile);
    void placeRun(places::Id id) { places::Tile tile; tile.id = id; placeRun(tile); }
    bool placeAccept();
    void foldCollections(); // Blades: the collections as one blade of tiles.
    void bindCollectionTile(size_t index);
    hub_layout::Layout hubLayout() const;
    void hubTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void stripsTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void snitchTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    bool snitchClick(float x, float y, bool double_click);
    // Snitch's profile picture (top left): Up from the row focuses it, Enter/A/click opens Profil.
    bool snitchProfileFocused() const;
    void snitchFocusProfile(bool focus);
    void snitchLoadAvatar(); // The Steam account's picture from the client's cache, once per account.
    bool snitch_profile_focus_ = false;
    float snitch_profile_progress_ = 0; // Eased 0..1 like quick_progress_: the picture lifts and its ring fades in.
    ImageBytes snitch_avatar_;
    uint64_t snitch_avatar_account_ = ~0ULL;
    // Glassy home (src/app/glassy.cpp, src/ui/glassy_layout.hpp, src/ui/glassy_renderer.cpp):
    // three floating smoked frosted-glass panels (library list, poster showcase, logo + description/actions).
    bool glassyActive() const;
    bool glassyTopFocused() const { return glassy_top_ >= 0 && glassyActive(); }
    bool glassyActionsFocused() const { return glassy_action_ >= 0 && glassyActive(); }
    void glassyFocusTop(int item);
    void glassyFocusAction(int action);
    void glassyVertical(int amount);
    void glassyHorizontal(int amount);
    bool glassyAccept();
    bool glassyBack();
    bool glassyClick(float x, float y, bool double_click);
    void glassyHover(float x, float y);
    bool glassyWheel(float x, float y, int delta);
    void glassyEnsureVisible(bool snap = false);
    void glassyTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    void glassyCategoryChanged();
    void fillGlassyContext(ViewContext& context);
    float psfiveScale() const; // psfive_layout::sizeScale of the tile size setting.
    // A game category other than Recent shown in the row: its first row_games games, then a
    // "Wszystkie" tile opening the category's library.
    bool psfiveAllTile() const;
    bool psfiveButtons() const; // The focused tile is a game with buttons.
    // The buttons have the focus (not while the details under them are shown: the sheet has it).
    int psfiveActionCount() const { return psfive_layout::action_count + (psfive_pill_.width > 0 ? 1 : 0); }
    bool psfiveActions() const { return psfive_action_ >= 0 && psfive_details_ < 0 && psfiveActive() && psfiveButtons(); }
    void psfiveFocusAction(int action);
    // The top bar (Up from the row): three category tabs, optional "Więcej...", Widgets (drawer)
    // and Menu (the quick bar). psfive_top_ counts them in that
    // order; -1: not focused.
    bool psfiveTopFocused() const { return psfive_top_ >= 0 && psfiveActive(); }
    bool psfiveTopAvailable() const;
    bool psfiveTopActive() const;
    float psfiveMenuScroll() const; // Animated offset, shared by drawing and pointer input.
    std::vector<size_t> psfiveTabs() const; // The first psfiveVisibleTabs() category indices, in shelf order.
    size_t psfiveVisibleTabs() const; // Three; with "Ikony zamiast nazw" up to six, before "Więcej...".
    int psfiveTabCount() const; // Includes "Więcej..." when there are more categories.
    int psfiveActiveTab() const;           // The tab of the shown category; -1: none.
    void psfiveSelectTab(int tab, bool keep_focus);
    void psfiveFocusTop(int item);
    void psfiveTopActivate();
    void psfiveTarget(size_t index, float& x, float& y, float& size, float& aspect, float& delay) const;
    bool psfiveAccept(); // Enter/A: a game tile opens its details (or goes down to its buttons), a button acts.
    bool psfiveOpensDetails() const; // The focused game opens its details on Enter/A/double click (the default game action).
    void psfiveActivate();
    void psfiveHorizontal(int amount);
    void psfiveVertical(int amount);
    void psfiveClickCard(size_t index, bool double_click);
    void psfiveHover(float x, float y);
    bool psfiveClick(float x, float y, bool double_click); // The buttons; false: not on one.
    bool artBlocked(const Game& game, CoverMessage::Kind kind) const;
    // Library screen with only one shelf category's games (its own title and view options).
    void openCategoryLibrary(const std::string& id);
    // The pad's View on the home screen: the library of the focused row (Ostatnio grane: Wszystkie gry, or
    // Ostatnio grane itself when it is a tab), a console's or store's tile its own; in a library, the next tab.
    void viewButton();
    const std::vector<Game>& librarySource() const;
    void openCategoryMenu();
    void ensureCategoryCursorVisible();
    bool categoryRailActive() const;
    void focusCategoryRail(bool focus);
    // First-run walkthrough (src/app/tour.cpp). Starts over the home screen (leaving Settings).
    void startTour();
    void tourEnter(int step, bool backwards = false);
    // Opens the panel the step describes if it is not open yet; true when it opened now.
    bool tourOpenPanel();
    void tourClosePanels();
    void tourNext();
    void tourPrevious();
    void tourPress(int button);
    void tourFinish();
    void tourSetup(int index); // A card of the last step.
    void tourLayout(int option, bool keyed);
    void tourFocusButton(int amount);
    void tourClick(float x, float y);
    void tourHover(float x, float y);
    void tickTour(float dt, bool& needs_paint);
    void tourView(TourView& view) const;
    bool tourOffers(int step) const;       // Whether this home has what the step (tour::Step) is about.
    int tourStep(int from, int by) const;  // The next one offered that way; `from` when there is none.
    settings_ui::Rect tourTabs() const;
    float tourPanel() const; // The width of the panel its step shows; 0 without one.
    bool tourCardAtBottom() const;
    int tourIcons() const;
    // Built-in Soundtrack Player (src/app/music_player*.cpp): YouTube streaming via yt-dlp + Steam OST.
    void initMusicPlayer();
    void shutdownMusicPlayer();
    void openMusicPlayer();
    void closeMusicPlayer();
    void openMusicPopup();
    void closeMusicPopup();
    void tickMusicPlayer(float dt, bool& needs_paint, bool& decorative);
    void musicBuildCatalog();
    void musicScanSteamSoundtracks();
    void musicCheckInstalls();
    void musicInstallFinished(const soundtrack_catalog::Album& album);
    void musicOpenCatalogIndex(int index);
    void musicOpenGame(const Game& game);
    void musicSearchYoutube(const std::wstring& query);
    void musicSwitchGameAlternative();
    const Game* musicFindAlbumGame(const soundtrack_catalog::Album& album) const;
    void musicOpenAlbumGame();
    void musicOpenPlayingAlbum();
    void musicPlayAlbum(const soundtrack_catalog::Album& album, int track_index, bool shuffle = false, double start_pos = 0.0);
    void musicPlayTrackIndex(int index, double start_pos = 0.0);
    void musicTogglePlayPause();
    void musicStop();
    void musicNext(bool from_eof = false);
    void musicPrevious();
    void musicSeek(double seconds);
    void musicSetVolume(float volume);
    void musicToggleShuffle();
    void musicCycleRepeat();
    void musicToggleFavorite(const std::string& id);
    bool musicIsFavorite(const std::string& id) const;
    void musicSaveSession(bool force = false);
    void musicPrefetchNext();
    void musicPrepareNextTrack(const soundtrack_catalog::Track& track);
    void musicCancelPrebuffer();
    void musicWarmAlbumUrls(const std::vector<std::string>& youtube_ids);
    int musicImageSlot(const std::string& key, bool backdrop);
    int musicCoverSlotFor(const std::string& key, const std::filesystem::path& cover_file, const std::string& game_key);
    int musicAlbumSlot(const soundtrack_catalog::Album& album) const;
    music_ui::ScreenLayout musicScreenLayout() const;
    const Game* musicBackdropGame() const;
    int musicBackdropSlotFor(const Game& game);
    void musicSyncBackdrop();
    void musicFillNow(music_ui::NowPlaying& out) const;
    void musicFillView(music_ui::View& out, bool desktop);
    void musicFillPopup(music_ui::PopupView& out) const;
    void musicFillDesktopBar(music_ui::DesktopBarView& out) const;
    bool musicCharacter(wchar_t ch);
    bool musicPad(int dx, int dy, bool accept, bool back, bool x, bool y, bool lb, bool rb);
    bool musicClick(float x, float y, bool double_click);
    bool musicMove(float x, float y);
    bool musicPopupClick(float x, float y);
    bool musicDesktopBarClick(float x, float y);
    bool musicDesktopBarMove(float x, float y);
    bool musicDesktopBarShown() const;
    music_ui::DesktopBarLayout musicDesktopBarLayout() const;
    void musicSyncMediaPublisher();
    void musicMediaCommand(media_session::Command cmd);
    void musicStartStreamWorker(const soundtrack_catalog::Track& track, double start_pos);
    void musicBeginYtDlpDownload();
    void musicOnYtDlpReady(const std::wstring& error);
    // Integracje i AI → Gdzie skończyłeś (src/app/save_resume.cpp).
    void saveResumeEnsureCatalog();
    const save_resume::Entry* saveResumeFor(const Game& game);
    const save_resume::Entry* saveResumePeek(const Game& game) const;
    void saveResumeRequest(const std::string& id);
    void saveResumeRequestSynopsis(const std::string& id, const save_resume::Entry& entry);
    void saveResumeRefreshAll();
    void saveResumeScanCatalog(bool force);
    void saveResumeSessionEnded(const Game& game);
    std::vector<settings_ui::Row> saveResumeSettingsRows();

