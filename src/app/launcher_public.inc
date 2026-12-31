// Public API and worker message handlers of Launcher (included inside class Launcher).
    ~Launcher();
    bool initialize(HWND hwnd);
    void onLibrary(std::unique_ptr<LibraryMessage> library);
    void onLibraryWorkerError(std::unique_ptr<LibraryWorkerErrorMessage> message);
    void onCover(std::unique_ptr<CoverMessage> cover);
    void openBulkCovers(std::vector<Game> games = {}, bool start = false); // Every public game when empty; start: no Start step.
    void onBulkCovers(std::unique_ptr<BulkCoversMessage> message);
    void onSteamSync(std::unique_ptr<SteamSyncMessage> message);
    bool bulkCoversOpen() const { return bulk_ui_.open; }
    bool dualSenseSetupOpen() const { return dualsense_.setup.open; } // Obsługa DualSense przez Bluetooth (dualsense_bt.cpp).
    void bulkCoversKey(WPARAM key, bool repeated);
    void bulkCoversClose();
    void onFriends(std::unique_ptr<FriendsMessage> message);
    void onAvatar(std::unique_ptr<AvatarMessage> message);
    void onAudio(std::unique_ptr<AudioMessage> message);
    void onMetadata(std::unique_ptr<MetadataMessage> message);
    void rebuildUninstalledSteamGames(const std::unordered_map<uint32_t, std::wstring>& cached_names = {});
    void onStore(std::unique_ptr<StoreMessage> message);
    void loadWorkshopWallpapers(int page = 0); // A page after the first is added to the gallery.
    void subscribeWallpaper(const GridAsset& asset);
    void onArtworkBrowser(std::unique_ptr<ArtworkBrowserMessage> message);
    void onPcLibrary(std::unique_ptr<PcLibraryMessage> message);
    // A store's installation data changed (registry/manifests, startPcWatcher): one rescan.
    void onStoreChange(std::unique_ptr<StoreChangeMessage> message);
    void onStoreImport(std::unique_ptr<StoreImportMessage> message);
    void onCrop(std::unique_ptr<CropMessage> message);
    void onGameActivity(std::unique_ptr<GameActivityMessage> message);
    // Games started outside the launcher become sessions ("W grze"), as if launched here.
    void onRunningGames(std::unique_ptr<RunningGamesMessage> message);
    void onPlugins(std::unique_ptr<PluginsMessage> message);
    void onCustomGames(std::unique_ptr<CustomGamesMessage> message);
    void onDrmFree(std::unique_ptr<DrmFreeMessage> message);
    void onDashboard(std::unique_ptr<DashboardMessage> message);
    void onScreensaver(std::unique_ptr<ScreensaverMessage> message);
    void onPreview(std::unique_ptr<PreviewMessage> message);
    void onAchievements(std::unique_ptr<AchievementsMessage> message);
    void onControllerCount(size_t count);
    void onControllers(std::unique_ptr<ControllersMessage> message);
    void onHeadphones(std::unique_ptr<HeadphonesMessage> message);
    // Screensaver (src/app/screensaver.cpp). Keyboard and mouse messages pass this gate
    // first; true = swallowed (it is running, or the input that ended it is still arriving).
    bool screensaverActive() const { return saver_.active; }
    // Frames a second it needs: its slow pans look right at 30; with no artwork to show there is only
    // a glow drifting over a dim screen, and 10 are enough once the intro fade is over.
    int screensaverRate() const {
        const bool glow_only = saver_.scanned && saver_.playlist.empty() && saver_.current.key.empty() &&
                               saver_.time > screensaver::intro_seconds;
        return glow_only ? 10 : 30;
    }
    bool qeCategories() const { return settings_.qe_categories; }
    bool settingsIconsOnTop() const { return settingsOpen() && settings_state_.icons_top; }
    // The side panel (side_panel.cpp): on, and the next section of it.
    bool panelCombined() const;
    void panelStep(int amount);
    // Szukaj (finder.cpp): on, and the next group of what was found.
    bool finderShown() const;
    void finderGroupStep(int amount);
    void swallowNextChar() { swallow_next_char_ = true; }
    bool trailerFullscreenSupported() const;
    bool trailerFullscreenReady() const;
    void openTrailerFullscreen();
    void closeTrailerFullscreen();
    // Tryb TV: the mouse pointer hides after a few seconds without moving (a pad in hand); it comes back with the mouse.
    bool pointerIdle() const;
    void bindLaunchArt();
    bool launchAnimationActive() const { return launch_animation_started_.has_value(); }
    bool screensaverInput(UINT message, WPARAM wparam, LPARAM lparam);
    // User-added games: Settings → Library editor panel (src/app/my_games.cpp).
    // Edytuj metadane opened over it (Identyfikuj grę under its poster) takes the input; the panel waits beneath.
    bool customEditorOpen() const { return custom_editor_.open && !desktop_meta_.open; }
    bool customEditorDropdownOpen() const { return custom_editor_.open && custom_editor_.dropdown.open; }
    void customEditorDropdownWheel(int step);
    bool customEditorLimitOpen() const { return custom_editor_.open && custom_editor_.limit_open; }
    void customEditorLimitWheel(int step) { customEditorLimitStep(step); }
    // Tryb TV's Edytuj metadane (the game's menu): the desktop window's dialog as a layer.
    bool metadataOpen() const { return desktop_meta_.open && !desktop_mode_; }
    bool libraryDialogOpen() const { return library_dialog_.open; }
    void notePress() { pressed_at_ = std::chrono::steady_clock::now(); } // Enter, A, the mouse: the button gives way.
    void libraryDialogKey(WPARAM key, bool repeated);
    void customEditorKey(WPARAM key, bool repeated);
    void customEditorPaste();
    // The launcher's own file/folder picker (src/app/file_browser.cpp), over every screen and panel.
    bool fileBrowserOpen() const { return file_browser_.open; }
    void fileBrowserKey(WPARAM key, bool repeated);
    void fileBrowserWheel(int amount);
    bool cropOpen() const { return screen_ == ScreenMode::crop; }
    bool downloadsOpen() const { return screen_ == ScreenMode::downloads; }
    bool glanceOpen() const { return screen_ == ScreenMode::glance; }
    bool screenshotsOpen() const { return screen_ == ScreenMode::screenshots; }
    bool musicPlayerOpen() const { return screen_ == ScreenMode::music; }
    bool musicPopupOpen() const { return music_.popup_open; }
    bool musicKey(UINT key, bool repeat);
    bool musicPopupKey(UINT key, bool repeat);
    bool musicWheel(float x, float y, int delta);
    void musicUp();
    void musicDesktopBarUp();
    void openScreenshots(std::string game_filter = {});
    void closeScreenshots();
    void refreshScreenshots();
    void captureScreenshot(bool manual_button = false);
    screenshots::GameInfo shotGame(const std::string& key) const;
    void addToGallery(const screenshots::Entry& saved);
    // Clips (src/app/clips.cpp).
    void askClipSupport();
    bool clipReady() const; // The last seconds of the game in play are there to be saved.
    void tickClips();
    void stopClips();
    void saveClip();
    bool shotOrClip(uint32_t key);
    void shotLetGo();
    void deleteSelectedScreenshot();
    void openScreenshotFolder();
    bool tickScreenshots(float dt);
    void screenshotsSetFilter(std::string game_filter = {});
    void screenshotsOpenDropdown(bool open);
    void screenshotsOpenConfirm();
    void screenshotsArtArrived(const std::string& key, CoverMessage::Kind kind, const ImageBytes& image);
    void screenshotsMove(int dx, int dy);
    void screenshotsAccept();
    void screenshotsShow(const std::string& id);
    bool screenshotsBack();
    bool screenshotsKey(WPARAM key);
    void screenshotsClick(float x, float y);
    void screenshotsHover(float x, float y);
    void screenshotsWheel(int delta);
    void desktopScreenshotsHit(const desktop_ui::SheetHit& hit);
    bool screenshotsRecordKey(WPARAM key, bool repeated = false);
    void screenshotKeyboardHotkey();
    bool screenshotKeyBinding(uint32_t& mods, uint32_t& vk) const;
    bool screenshotPadBinding(uint32_t& buttons, bool& lt) const;
    std::wstring screenshotKeyLabel() const;
    std::wstring screenshotPadLabel() const;
    void configureScreenshotHotkey();
    void updateScreenshotHotkey();
    bool pollScreenshotPad(const PadReading& reading);
    bool glanceAvailable(bool allow_closing = false) const;
    void openGlance();
    void closeGlance();
    void requestGlance(bool refresh = false);
    void onGlance(std::unique_ptr<GlanceMessage> message);
    void glanceMove(int dx, int dy);
    void glanceSection(int section);
    void glanceStepSection(int amount);
    void glanceChip(int index); // One outlet, one month: the chips over the cards.
    std::vector<glance::OwnedGame> glanceGames() const;
    void syncGlanceLibrary();
    bool tickGlance(float dt);
    void glanceAccept();
    void openGlanceBrowser(const std::wstring& url, bool embedded = false);
    void companionVideo(const std::wstring& url);
    void glanceClick(float x, float y);
    // Co nowego (src/app/updates.cpp): the new version's changes once after an update (Modal::whats_new).
    bool whatsNewOpen() const { return whats_new_.open; }
    void whatsNewScroll(float amount); // Logical pixels; the mouse wheel.
    // Big Box (src/app/big_box.cpp, src/ui/big_box_view.hpp): the library's view with the focused game's box in 3D,
    // leaning to the pointer, turned by a drag or the right stick; a click, R3 or F2 shows its back.
    bool libraryBigBox() const;
    bool boxShown() const;                // The focused game's box in 3D: Big Box, or Lista+ and Album with Pudełko.
    settings_ui::Rect boxPlace() const;
    game_case::Kind bigBoxKind() const;
    bool bigBoxReachable() const;
    bool bigBoxOver(float x, float y) const;
    bool tickBigBox(float dt);
    void bigBoxStick(int16_t x, int16_t y);
    void bigBoxTurn();
    bool bigBoxPress(float x, float y);
    void bigBoxDrag(float x, float y);
    void bigBoxRelease(bool cancelled = false);
    // The back of a box, its spine and the game's manual (src/app/game_manual.cpp, src/artwork/case_extras.hpp), and
    // Instrukcja: the manual read like its booklet (Modal::game_manual, src/ui/game_manual_view.hpp).
    void requestCaseExtras(const Game& game);
    bool boxScansWanted(const Game& game) const;
    void fetchGameBoxScan(const Game& game, bool report_note = false);
    void caseExtrasArrived(uint32_t generation, const std::string& key, const std::string& id, const CaseArt& art);
    Game caseGame(const Game& source) const;
    std::string caseArtId(const Game& game) const;
    bool caseArtReady(const Game& source) const;
    void prefetchCases();
    void forgetCaseArt();
    void fetchBoxList();
    std::filesystem::path gameManualFile(const Game& game) const;
    bool gameManualAvailable(const Game& game) const;
    void openGameManual(const Game& game);
    void closeGameManual();
    void requestManualPages();
    void manualPageArrived(uint32_t generation, int page, int count, std::vector<uint8_t> png);
    void manualTurn(int spreads);
    void manualKey(WPARAM key, bool repeated);
    void manualClick(float x, float y);
    void manualStick(int16_t x, int16_t y);
    void manualHints(ViewContext& context) const; // input_hints.cpp
    bool tickGameManual(float dt);
    // Disc art is wanted: Coverflow's discs, or the one beside Big Box's box.
    bool discArt() const;
    // Profil (src/app/profile.cpp): the player's page over the launcher, a modal layer
    // (Modal::profile) opened from its widget in the drawer and the desktop window's widgets.
    bool profileOpen() const { return profile_.open; }
    // Centrum powiadomień (Modal::notifications, src/app/notifications.cpp).
    bool notificationCenterOpen() const { return notification_center_.open; }
    void openNotificationCenter();
    void closeNotificationCenter();
    // Moonlight streaming confirmation & settings dialog (Modal::stream_dialog, src/app/moonlight_stream.cpp).
    bool streamDialogOpen() const { return moonlight_.dialog.open; }
    void openStreamDialog(const Game& game);
    void closeStreamDialog();
    void streamDialogWheel(int delta);
    void toggleNotificationCenter();
    void notificationsScroll(float delta);
    bool profileAvailable() const;
    void openProfile(profile_ui::Section jump_to = profile_ui::Section::close);
    void closeProfile();
    void profileKey(WPARAM key, bool repeated);
    void profileClick(float x, float y);   // Logical coordinates, as the renderer's viewport.
    void profilePointer(float x, float y); // Hover.
    bool profilePointerOver(float x, float y) const;
    void profileScroll(float amount);      // Logical pixels; the mouse wheel and the shoulders.
    // Optional Aurelia pages share one modal and the same controls on desktop and TV.
    void openAurelia(const Game* game = nullptr, bool intro = false);
    void closeAurelia();
    void aureliaKey(WPARAM key, bool repeated);
    void aureliaClick(float x, float y);
    void aureliaScroll(int rows);
    void aureliaCharacter(wchar_t character);
    bool aureliaTyping() const { return aurelia_ui_.open && aurelia_ui_.input_focus && !aurelia_ui_.confirmation; }
    void aureliaDesktopClick(desktop_ui::SheetHit hit); // The desktop dialog's recorded controls.
    // A Steam friend's conversation in the drawer (src/app/friend_chat.cpp, ui/friend_chat_view.hpp).
    bool friendChatOpen() const { return friends_open_ && friends_list_ && friend_chat_.open; }
    bool friendChatTyping() const { return friendChatOpen() && !friend_chat_.back_focus; }
    void openFriendChat(uint64_t id, const std::wstring& name, const std::wstring& presence);
    void closeFriendChat(); // Back to the list (its draft kept for this account).
    void friendChatKey(WPARAM key, bool repeated);
    void friendChatCharacter(wchar_t character);
    void friendChatClick(float x, float y); // Drawer-relative.
    void friendChatScroll(float amount);
    void friendChatSend();
    void friendChatReconnect();
    bool tickProfile(float dt);
    // The home (any layout) with no menu, panel or dialog over it: Glance's and the companion's tiles.
    bool homeOverlayAvailable(bool allow_closing = false) const;
    // Where this layout puts Glance and Towarzyszka (src/ui/home_widgets.hpp), and their free-standing
    // tiles or Flix pills (none on Metro and XMB, where they are tiles of the layout).
    home_widgets::Placement homeWidgets() const;
    home_widgets::Spots homeWidgetSpots() const;
    // "Pasek u góry" (src/app/main_tabs.cpp): the launcher's own tabs, the category beside them, the page behind Więcej.
    int main_tab_focus_ = main_tabs::no_focus, main_more_ = 0, screen_slide_dir_ = 0;
    bool homeTopFits() const;
    bool mainTabs() const;            // Switched on, in a layout that takes them.
    bool homeCategoriesOff() const;   // The layout's own strip or tabs give way (tabs, or nothing at the top).
    bool mainTabsShown() const;
    bool mainTabsReady() const;
    bool mainTabsFocused() const;
    std::vector<main_tabs::Tab> mainTabList() const;
    int mainTabIndex() const;
    float mainTabsTaken() const;
    main_tabs::Layout mainTabsLayout() const;
    void mainTabFocus(int index);
    void mainTabMove(int amount);
    void mainTabAccept();
    void mainTabStep(int amount);
    void mainTabGo(main_tabs::Tab to);
    void openMainMore();
    void mainMoreMove(int dx, int dy);
    void mainMoreAccept();
    bool mainCategoryShown() const;
    void mainCategoryStep(int amount);
    int mainTabsAt(float x, float y) const; // A tab, main_tabs::picker_focus or main_tabs::no_focus.
    int mainMoreAt(float x, float y) const; // -1: none.
    bool mainTabsClick(float x, float y);
    void mainMoreClick(float x, float y);
    void mainTabsContext(ViewContext& context);
    void quickRun(quick_menu::Action action);
    void bottomBar(); // Down past the last row: the quick bar, or nothing with the tabs on.
    // Flix → Pasek boczny (src/app/flix_rail.cpp): the focused and hovered icon (-1: none).
    int flix_rail_focus_ = -1, flix_rail_hover_ = -1;
    bool flixRailShown() const;
    bool flixRailFocused() const;
    void flixRailInset() const; // flix_layout::rail for this frame.
    std::vector<flix_rail::Item> flixRailItems() const;
    int flixRailActive(const std::vector<flix_rail::Item>& items) const;
    void flixRailFocus(int index); // -1: back to the tile.
    void flixRailMove(int amount);
    void flixRailAccept(int index);
    int flixRailAt(float x, float y) const; // Layout coordinates; -1: none.
    // The icon of a default category (Platformy PC, Emulacja, Wydawcy, Developerzy, Ulubione); 0 otherwise.
    wchar_t categoryGlyph(size_t category) const;
    // The TV home without games (src/ui/empty_library.hpp): its reason, its buttons and their focus.
    empty_library::Reason emptyLibraryReason() const;
    bool undoLast();
    bool noticeOffers() const;     // Discord's toast (a call, a message) is shown, with its buttons.
    bool noticePress(int button);  // The toast's button; false: it has no such button.
    bool emptyHomeActive() const;
    empty_library::Layout emptyHomeLayout() const;
    void emptyHomeMove(int amount);
    void emptyHomeActivate(int action);
    bool emptyHomeClick(float x, float y, bool double_click);
    int empty_focus_ = 0, empty_hover_ = -1;
    // Glance's shortcut on the default home: atop the right column, or under the companion's tile while she is on.
    float glanceTop() const { return settings_.companion ? companion_ui::glance_top : glance_ui::shortcut_top; }
    // Towarzyszka: her home tile and tick (companion.cpp), requests to her model
    // (companion_request.cpp), her answers (companion_answer.cpp), the chat (companion_chat.cpp,
    // companion_input.cpp) and her mind's screen (companion_mind_view.cpp).
    bool companionOpen() const { return screen_ == ScreenMode::companion; }
    bool companionAvailable(bool allow_closing = false) const;
    bool companionTyping() const {
        if (companionOpen() && companion_.chat.feed) return !friends_open_ && companion_.feed.view.typing();
        return companionOpen() && !friends_open_ && companion_.chat.focus == companion_ui::focus_input && !companion_.chat.ended && !companion_.chat.archive &&
               !companion_.chat.viewer && !companion_.chat.mind && !companion_.chat.feed && !companion_.picker.open;
    }
    void openCompanion();
    void closeCompanion();
    void companionMove(int dx, int dy);
    void companionAccept();
    void companionClick(float x, float y);
    std::wstring companionGameUrl(const std::wstring& title) const;
    bool companionLinkClick(float x, float y);
    void companionPointer(float mouse_x, float mouse_y);
    // Settings → Interfejs → Dostosuj wygląd (theme_studio.cpp).
    bool themeStudioOpen() const;
    void themeStudio(bool open);
    void themeStudioKey(WPARAM key, bool repeated);
    void themeStudioChar(wchar_t ch);
    void themeStudioWheel(float amount);
    void themeStudioClick(float x, float y);
    void themeStudioDrag(float x, float y);
    void themeStudioRelease();
    void themeStudioHover(float x, float y);
    bool themeStudioHot(float x, float y) const;
    bool themeAnimate(float dt);
    void themeTouch();     // The user did something: the preview's demo stops and the home returns to where it was.
    void themeDemoStep();
    void themeRefreshHome(bool black);
    int themeWantedExample() const;
    void themeSyncExample();
    void themeClearWallpaper();
    void themeApplyExample();
    std::vector<theme_ui::Option> themeOptions(theme_ui::Tab tab, bool adv, bool desktop);
    void themeResetTab();
    float themeSliderStep(int option) const;
    void themeBuildOptions();
    void themeLoadAudio();
    void themeEnsureVisible();
    void themeSetTab(int tab);
    void themeChooseCard(int option, int card);
    void themeToggle(int option);
    void themeSetLevel(int option, float level);
    void themeAction(int option);
    void themeApplyLook(const AppSettings& look);
    void themeRevert();
    void themeBeginSave();
    void themeSaveLook();
    void themeLoadLook(int index);
    void themeDeleteLook(int index);
    void themeActivateBar();
    void themeRefreshActive();
    // The ready-made and saved looks (theme_looks.cpp).
    std::vector<std::wstring> themeLookNames(int* builtins) const;
    bool themeLookFor(const std::wstring& name, AppSettings& look) const;
    int themeMatchingLook(const std::vector<std::wstring>& names) const;
    void themeListLooks();
    settings_ui::Row readyLookRow();
    bool readyLookChoose(const settings_ui::Row& row);
    std::vector<std::wstring> ready_looks_; // Interfejs → Gotowy wygląd: its choices after Własny.
    theme_ui::State theme_;
    AppSettings theme_backup_;
    void companionPicker(bool open);
    void companionPickerKey(WPARAM key, bool repeated);
    void companionPickerClick(float x, float y);
    void companionChoose(companion::Look look);
    // Her photo of this chat enlarged over it (a click on it, or the "…" menu); a click, Back, Enter or A closes it.
    void companionViewer(bool open);
    bool companionPhotoShown() const; // The log shows her photo (and its picture is here).
    // "…" → "Umysł i pamięć": 3D holographic memory/knowledge sphere and character telemetry panel.
    void companionMind(bool open);
    void companionMindDeleteConfirm(bool open);
    void companionMindDeletePick(bool remove);
    // Her hidden thoughts are masked: Pokaż shows the selected one (Ukryj masks it again), the live
    // bar's click the one she is thinking now. Shown only for this visit of the screen.
    void companionMindReveal();
    void companionMindLiveReveal();
    bool companionThoughtShown(uint64_t at, std::wstring_view text) const;
    std::vector<CompanionView::MindNode> companionMindNodes() const;
    CompanionView::MindTelemetry companionMindTelemetry() const;
    void companionApplyCollections(const std::vector<companion::tools::CollectionMutation>& mutations);
    void companionType(wchar_t character);
    bool companionPasteKey(WPARAM key, bool repeated);
    void companionPaste();
    void companionErase();
    void companionSend(std::wstring text);
    void companionQuick(); // Pad Y: "W co mam zagrać?".
    void companionScroll(int amount); // + towards older messages; on her mind screen it turns the sphere.
    // The mouse wheel (WHEEL_DELTA units): scrolls her chat; on her mind screen it zooms the sphere.
    void companionWheel(int delta);
    void companionTest();
    void companionReset(bool keep_screen = false); // Another account, character or the feature switched off.
    bool tickCompanion(float dt);
    void onCompanion(std::unique_ptr<CompanionMessage> message);
    // Phone access (companion_remote.cpp): the server's work on the UI thread, as JSON for her page.
    void onRemote(std::unique_ptr<RemoteMessage> message);
    std::string remoteState();
    std::string remoteSend(std::wstring text);
    std::string remoteLook(const std::string& key);
    std::string remoteRestart();
    void companionRemoteSync(); // Starts or stops the server as Settings say.
    bool remote_key_checked_ = false; // Its key read from (or moved to) companion_remote.key once.
    std::vector<companion::GameFact> companionGames() const;
    companion::Look companionLook() const;       // The host: the look chosen in Settings.
    companion::Persona companionPersona() const; // Hers.
    companion::Persona companionPersonaOf(companion::Look look) const; // Every companion keeps her own.
    avatar::Rig& companionRig(companion::Look speaker); // The guest's rig for her lines, else the host's.
    void companionFlush(); // Her reply said at once: the line being typed and every message still waiting.
    void companionBegin(); // A new conversation: she opens it (a hidden first turn).
    void companionBeginAwake(); // The same, unless she is asleep: then the empty chat waits, ended, for her morning.
    // The chat's "…" menu (Zawołaj / Pożegnaj, Wyczyść czat).
    void companionMenu(bool open);
    std::vector<companion_ui::MenuItem> companionMenuItems() const;
    void companionMenuPick(int row);
    void companionClear(); // A new conversation: the log and her context go (the old one stays in her history).
    // Her conversations between starts (src/app/companion_chat_store.cpp, net/companion_chats.hpp).
    uint64_t companionNow() const;            // Local wall-clock seconds (companion_.clock).
    void companionLoadChat();                 // Opening the chat: hers resumed, or a new day's.
    void companionSaveChat();                 // On a worker, in order.
    int companionMessages() const;            // Everything in the conversation (the cap counts it).
    int companionMessageLimit() const;        // 30 / 45 / 90, read live from the reply-length setting.
    void companionTrimTurns();                // Keep the opening and recent context, with room for her reply.
    bool companionResting() const;            // Ended, and her rest (or her night) is not over.
    // Her night by her own clock (src/app/companion_mind.cpp, mind::nightAt): in bed ~23:00–7:00
    // (an owl ~2:00–10:00), ±30 min a night; now and then a sleepless one. Asleep: nobody to talk to.
    std::optional<companion::mind::Night> companionNight(companion::Look look) const;
    bool companionAsleep(companion::Look look) const;
    bool companionBedtime() const;            // The host is off to bed now (or within the hour): her goodbye is goodnight.
    using CompanionAway = ::CompanionAway; // companion_state.hpp
    CompanionAway companionAway() const;      // Until the host can talk again (her rest after a conversation, her night).
    // The conversation ends: her goodbye (said already, or `farewell` added now) and her rest.
    void companionEnd(bool farewell);
    void companionRestart();                  // "Nowa rozmowa", once her rest is over.
    std::wstring companionChatNote() const;   // The ended field's text.
    void companionHistoryMenu();              // "…" → "Historia czatu": the menu lists them.
    void companionOpenArchive(int index);     // One of them, read only.
    void companionCloseArchive();             // Back to the live conversation.
    // Gamification (src/app/companion_affinity.cpp): each companion's sympathy and level (1–50,
    // affinity::max_level), the streak of days and her suggestions that pay when played.
    companion::affinity::State& companionAffinity(); // Loaded on first use (companion_affinity.txt).
    int companionLevel(companion::Look look) const;  // 1 until loaded.
    // Their stage (affinity::effectiveStage; gamification off: affinity::unlevelled_stage) and how
    // much jealousy fits her now (affinity::jealousy: her character's exclusivity, her day).
    companion::affinity::Stage companionStage(companion::Look look) const;
    companion::affinity::Jealousy companionJealousy(companion::Look look) const;
    // Who she talks with (companion_person.hpp): Settings → "Twoje imię lub ksywka" and "Twoja
    // płeć", else the gender she learnt from the chat. companionSyncPerson hands it to every request.
    companion::Person companionPerson() const;
    void companionSyncPerson() const;
    // The host's, while Settings → "Grywalizacja" is on; `reason` shows a toast (games, not messages).
    void companionAffinityGain(int64_t points, const wchar_t* reason = nullptr);
    void companionAffinityGainFor(companion::Look look, int64_t points, const wchar_t* reason = nullptr);
    void companionAffinityReset();                    // The host's back to level 1.
    // Her [granica] in a chat reply (alone, below affinity::boundary_level): a yellow card first,
    // then a red one with a small penalty that never takes a level; a toast and the badge's card.
    void companionBoundary();
    void companionRelationshipShift(const companion::Reply& reply);
    void companionRelationMenu();  // "…" → "Relacja i dystans": track, player distance cap and player gender.
    void companionRelationPick(int code);
    void saveCompanionAffinity();
    void companionLevelUp(companion::Look look, int from, int level); // Toast, badge pulse, her remark.
    void companionAffinitySuggested(const std::vector<std::wstring>& titles); // [[Titles]] of her reply.
    // A finished session: her suggestion (lately) or a first go at a never-played game pays.
    void companionAffinityPlayed(const std::string& key, uint64_t played_ms, const companion::Progress& before);
    companion::PromptExtras::Bond companionBond() const; // Her prompt's stage (level 0: gamification off).
    // Her costumes (companion_costumes.hpp): every character's from the embedded manifest, or a test's.
    const std::vector<companion::costumes::Costume>& companionCostumes() const;
    int companionCostume(companion::Look look) const; // The slot she wears (a locked choice: 0).
    std::wstring companionCostumeName(const companion::costumes::Costume& costume) const;
    bool companionCostumeUnlocked(const companion::costumes::Costume& costume) const;
    void companionCostumeMenu();   // "…" → "Zmień strój": the menu lists her costumes.
    void companionWear(int slot);
    // "…" → "Zresetuj sympatię": a dialog asks first (its red button resets, Anuluj keeps it).
    void companionResetConfirm(bool open);
    void companionResetPick(bool reset);
    std::vector<std::wstring> companionDiagnosticsLines() const; // "Pokaż diagnostykę": where the last answer's time went.
    // Her guests (src/app/companion_guest.cpp): another companion in the chat for a while.
    std::vector<companion::Look> companionGuestCandidates() const; // Every look but the host's and those asleep now.
    std::optional<companion::Guest> companionGuestPrompt() const;  // The guest the next request writes for.
    void companionInvite();     // "Zawołaj": one of the others comes in (she stays until sent off).
    void companionDismiss();    // "Pożegnaj": she says goodbye and goes.
    // After the player's message: a guest may drop in (once a day) or run off; returns the offline
    // line for that moment (empty: her usual answer).
    std::wstring companionGuestTyped();
    void companionGuestLeave(companion::GuestMoment moment); // Her goodbye asked for; she goes once it is said.
    void companionGuestGone(bool told); // She has left; `told`: the model hears it in a hidden turn.
    int companionGuestDay();    // yyyymmdd of the last visit on her own (companion_guest.txt).
    bool tickCompanionGuest(float dt);
    // A request on a worker. `kickoff` replaces the hidden opening turn of home and test requests;
    // `fallback` replaces her offline line (both for events and the roulette).
    void requestCompanion(CompanionMessage::Purpose purpose, std::wstring kickoff = {}, std::wstring fallback = {}, std::wstring shared_text = {});
    void companionChips(const std::vector<std::wstring>& titles, const std::vector<std::wstring>& prompts = {});
    // A title she wrote in [[ ]] → its library game: the digest she saw, else the game index.
    std::string companionGameKey(const std::wstring& title) const;
    using CompanionAccess = ::CompanionAccess; // companion_state.hpp
    CompanionAccess companionAccess() const;
    // Her memory (src/net/companion_memory.hpp): loaded on first use, saved on a worker.
    companion::Memory& companionMemory();
    std::shared_ptr<companion::semantic::Service> companionSemantic(bool start = true);
    void saveCompanionMemory();
    companion::cognition::State& companionCognition();
    void saveCompanionCognition();
    // Her mind (src/app/companion_mind.cpp, net/companion_mind.hpp): its state per companion, its
    // context and the moments that move it - the player's message (System 1, her face), her reply
    // (her appraisal), a conversation's start (gossip leaks) and end, a game session - her workspace
    // candidates for a prompt, her background web reading, her life for her diary and her Mind view.
    companion::mind::State& companionMindState();
    void saveCompanionMind();
    void companionSocialPrepare(companion::Look look);
    void companionSocialApply(const CompanionMessage& message, const companion::mind::Appraisal& appraisal);
    void companionSocialAxes(companion::Look look, companion::social::Delta delta, const std::wstring& reason, const std::string& turn);
    companion::mind::Context companionMindContext(companion::Look look) const;
    std::vector<companion::mind::Candidate> companionMindCandidates(companion::Look look, const std::wstring& query, bool chatting);
    void companionMindHeard(const std::wstring& text);
    void companionMindReplied(const CompanionMessage& message);
    void companionMindBegin();
    void companionMindEnd();
    void companionMindPlayed(const std::string& key, uint64_t played_ms);
    void companionDailyReading();
    // Her life in the background, while the launcher runs: a look every ten minutes (tick) - her
    // web reading when due, her diary filling in a long gap (companionLifeFill).
    void pollCompanionLife();
    void companionLifeFill();
    bool tickCompanionInitiative(float dt); // Spontaneous initiative (#21) when the chat pauses or after rest ends.
    // Her diary's plans or a gap filled in (lines: mind::parseEpisodes): into her life, and into
    // another companion's when she is in one.
    void companionMindEpisodes(std::string_view look_key, std::wstring_view lines, bool planned, uint64_t from);
    std::wstring companionOthersText(companion::Look look) const; // "Saki (Paryż), …": the other companions and their cities.
    std::wstring companionMindLife(companion::Look look, bool* invite);
    std::wstring companionPlanRules(companion::Look look) const;  // Her diary's plans: mind::planRules (empty: her day is planned).
    bool companionMindPeek(std::string_view id);                  // The Mind view's Odkryj: a private episode opened.
    using CompanionMindItem = ::CompanionMindItem; // companion_state.hpp
    std::vector<CompanionMindItem> companionMindItems(companion::Look look) const;
    // The real weather where she is (src/net/companion_weather.hpp): her trip's town or her home city
    // (`travelling` says which), refreshed in the background every 45 minutes or when she moves.
    std::wstring companionWeatherPlace(companion::Look look, bool* travelling) const;
    // Settings → Gdzie mieszkają into companion::setHomeCities (their clocks, homes and weather).
    void companionApplyHomes();
    void companionWeatherRefresh();
    // Her current report when it is fresh (three hours) and still where she is; nullptr otherwise.
    const companion::weather::Report* companionWeatherNow(companion::Look look) const;
    void companionForget();          // Settings → "Wyczyść pamięć".
    void requestCompanionSummary(bool reflection_trigger = false); // Finished chat or accumulated significant events.
    void companionRemember(const CompanionMessage& message); // Her reply, suggestions and notes.
    // Her mood as a conversation starts (src/net/companion_mood.hpp, memory on): loaded on first
    // use from companion_mood.txt, saved on a worker in order.
    companion::mood::State& companionMoodState();
    void saveCompanionMood();
    void companionMoodPlayed(const std::string& key, uint64_t played_ms); // A session ended: her suggestion? a late night?
    // Her reply arriving word by word (Gemini streaming): her last message grows as it comes.
    void companionStream(const std::wstring& heard);
    // Her photos (src/app/companion_photos.cpp): once per chat after the player's 2nd/3rd/5th
    // message, at most one a day; from her own subfolder of the chosen folder.
    void companionPhotoChat();          // A conversation begins: when she will send one.
    void companionFeed(bool open);
    void companionFeedReset();
    void pollCompanionFeed(bool force = false);
    void onCompanionFeed(std::unique_ptr<CompanionFeedMessage> message);
    void companionFeedImages();
    void companionFeedScroll(float amount);
    void companionFeedDiscuss(int index);
    void companionFeedAction(int hit);
    void companionFeedMove(int dx, int dy);
    void companionFeedComment();
    void companionFeedBack();
    bool tickCompanionFeed(float dt);
    std::vector<companion::feed::CommentAuthor> companionFeedAuthors(uint32_t seed);
    void companionPhotoTyped();         // The player sent a message.
    void onCompanionPhoto(std::unique_ptr<CompanionPhotoMessage> message);
    bool tickCompanionPhoto(float dt);  // A waiting photo appears once her line is out.
    std::vector<settings_ui::Row> companionPhotoRows() const;
    bool companionPhotoSetting(const settings_ui::Row& row); // Settings rows of hers; true when handled.
    void companionView(CompanionView& view) const;
    void companionMindFilter(companion_ui::MindFilter filter);
    void companionMindStepFilter(int direction);
    void companionBackup();
    void onCompanionBackup(std::unique_ptr<CompanionBackupMessage> message);
    std::optional<companion::chats::Conversation> companionChatSnapshot() const;
    std::vector<settings_ui::Row> companionSettingsRows() const; // Asystent (companion_settings.cpp).
    void browseCompanionImport(); // Folder picker for the open import-path dialog; fills its draft.
    std::vector<settings_ui::Row> companionVoiceRows() const;    // Its voice rows (ElevenLabs).
    std::vector<settings_ui::Row> companionModelRows() const;    // Provider, model, credentials, test.
    std::vector<settings_ui::Row> companionRemoteRows() const;   // Phone access: the switch and its addresses.
    bool companionSetting(const settings_ui::Row& row);          // Enter on one of those rows; true when handled.
    // Kopia i przenoszenie (transfer.cpp): its pages' rows, Enter on them, the background job.
    bool transferPage() const;
    std::vector<settings_ui::Row> transferSettingsRows() const;
    // Pamięć masowa (src/app/storage.cpp): drive bars, drill-down library, covers, duplicates and caches.
    void storageEnsureCacheLoaded();
    uint64_t gameSizeBytes(const Game& game) const;
    bool storagePage() const;
    void storageCancel();
    std::filesystem::path storageTrashTarget(const Game& game) const;
    void storageMeasure(bool force);
    void storageSyncLibrary();
    void storageLoadCovers();
    bool storageChoose(const settings_ui::Row& row);
    bool storageDeleteGame(const std::string& key);
    std::vector<settings_ui::Row> storageSettingsRows() const;
    settings_ui::Row storageSummaryRow() const;
    // Ustawienia → Profile (profiles.cpp).
    std::vector<settings_ui::Row> profileSettingsRows();
    bool profileSettingsActivate(const settings_ui::Row& row);
    bool profileSettingsChoose(const settings_ui::Row& row);
    std::wstring profileName(const profiles::Profile& person) const;
    const profiles::Profile& currentProfile() const;
    bool profileAllows(profiles::Action action) const; // The one gate: asked where a thing is done.
    bool profileMay(profiles::Action action);  // The same, telling the player when it is a no.
    bool profileSees(const Game& game) const;
    bool profileMayPlay(const Game& game);     // A child's games and time.
    uint32_t profileClosedCategories() const;
    void profileFilterSettings(std::vector<settings_ui::Row>& rows) const;
    profiles::TimeLeft profileTimeLeft() const;
    void loadPlayTime();
    void savePlayTime();
    void tickPlayTime(float dt);
    bool saveProfiles();
    // "Kto gra?" (profiles_sign_in.cpp): while open it takes every key, click and pad button.
    void askWhoPlays() { profiles_.sign_in.start = true; } // Before initialize(): nothing is shown until somebody came in.
    bool signInOpen() const { return profiles_.sign_in.open; }
    void openSignIn(bool start = false);
    void showSignIn(bool start);
    void rememberSignInArt();
    void askAdministrator(std::function<void()> approved);
    void closeSignIn();
    void signInChoose();
    void signInEnter(const std::string& id);
    void signInDigit(int digit);
    int signInLength() const;
    void signInTry();
    void signInBack();
    void signInKey(WPARAM key, bool repeated);
    void signInPadKey(int key);
    void signInPress();        // A pad's A: the person, the key or "Zasilanie" with the focus.
    bool signInPower() const;  // Whether that is offered.
    void signInClick(float x, float y);
    int signInHit(float x, float y) const;
    void signInHover(float x, float y);
    void tickSignIn(float dt, bool& needs_paint);
    sign_in::View signInView() const;
    bool editProfiles(const std::function<bool(profiles::Store&)>& change, bool own = false); // own: the person's own name, picture or PIN.
    bool storageSettingsActivate(const settings_ui::Row& row);
    bool transferSetting(const settings_ui::Row& row);
    void transferMeasure();
    // Games of Heroic, Lutris and Bottles that no store lists: looked for on a worker, then those not here yet.
    void foreignLook();
    std::vector<foreign_games::Found> foreignNew() const;
    void foreignAdd();
    void transferProgress(uint32_t generation, uint64_t done, uint64_t total);
    void transferFinished(uint32_t generation, const profile_transfer::Result& result, bool staged);
    void transferExport(const std::filesystem::path& folder);
    void transferStage();
    void transferPickBackup();
    void transferReadPlaynite(const std::filesystem::path& source);
    void transferStagePlaynite();
    std::vector<settings_ui::Row> lanTransferRows() const;
    void transferLanStartReceive();
    void transferLanStartSend();
    void transferLanReceiveProgress(uint32_t generation, const lan_transfer::ReceiveProgress& progress);
    void transferLanReceiveFinished(uint32_t generation, lan_transfer::ReceiveResult result);
    void transferLanSendProgress(uint32_t generation, const lan_transfer::SendProgress& progress);
    void transferLanSendFinished(uint32_t generation, lan_transfer::SendResult result);
    void transferClearLanTemp();
    void announceImport();   // The first start after an import: a notification.
    bool restartForImport(); // Starts Launchme again (updates.cpp) and closes this one.
    // Her reactions to the launcher (src/app/companion_events.cpp): the game hooks of
    // game_sessions.cpp and library_view.cpp report what happened; pumpCompanionEvents lets her
    // say one remark at a time in the home bubble while the player is looking.
    void companionNotice(companion::Event event);
    void companionSessionStarted(const Game& game, bool launched_here);
    void companionSessionEnded(const Game& game, uint64_t played_ms);
    void companionLibraryChanged(std::vector<std::string> added_keys);
    std::vector<companion::RosterEntry> companionRoster() const;
    void requestCompanionPremieres();
    void onCompanionEvent(std::unique_ptr<CompanionEventMessage> message);
    void pumpCompanionEvents();
    static std::vector<std::wstring> glancePremieres(int today_yyyymmdd); // Once a day, from Glance's calendar.
    // Her voice (src/app/companion_voice.cpp): ElevenLabs reads her line in the interface's
    // language while her text appears; in a duet each companion speaks with her own voice.
    bool companionVoiceFor(bool chat) const; // Voice on for the chat, or for her home remarks too.
    void companionSpeakLines(const std::vector<companion::Line>& lines);
    void companionHush();
    void companionVoiceTest();
    void requestCompanionVoiceStatus();
    void onCompanionVoice(std::unique_ptr<CompanionVoiceMessage> message);
    bool tickCompanionVoice(float dt);       // Her mouth follows the audio; true while she speaks.
    bool companionVoiceHolding() const { return companion_.voice.pending && companion_.voice.waited < 4.0f; } // Text waits for audio.
    // Who speaks for a companion: Settings' voice and model, else her character.txt's, then a built-in voice.
    elevenlabs::Speaker companionVoiceSpeaker(companion::Look look) const;
    std::wstring companionVoiceName(companion::Look look) const; // The voice she speaks with now ("Zofia").
    std::wstring companionVoiceProblem() const; // What went wrong, in words (empty: nothing).
    // The game index (src/app/game_index.cpp): what the launcher knows about each library game -
    // dates, genres, tags, studios, scores, HowLongToBeat - for her tools, Szczegóły and the
    // library's year sort and genre filter. Its worker reads the caches and fills gaps slowly.
    void startGameIndex();
    void syncGameIndex();     // The library changed: a snapshot goes out once it settles.
    void tickGameIndex();
    // Zagraj w to (play_next.cpp): the row's games, and why the focused one is in it ("" outside the row).
    void tickPlayNext();
    // Dawniej grane (src/app/past_games.cpp).
    void loadPastGames();
    void savePastGames();
    void notePastGames();
    std::vector<Game> pastGames() const;
    void forgetPastGame(const Game& game);
    void eachKnownGame(const std::function<void(const Game&)>& visit) const;
    std::vector<Game> playNextGames() const;
    std::wstring playNextReason(const Game& game) const;
    void tickGameLight(float dt);
    void gameIndexTouch(std::vector<std::string> keys); // Their cached descriptions changed.
    void gameIndexMerge(const std::string& key, game_index::Source source, game_index::Patch patch);
    void onGameIndex(std::unique_ptr<GameIndexMessage> message);
    // Szczegóły: the fields the store page/local data left empty, from the index; true when filled.
    bool completeDetails(GameDetails& details, const Game& game) const;
    std::vector<game_index::LibraryGame> gameIndexGames() const;
    // The game roulette in her chat (src/app/companion_roulette.cpp); her verdict waits in
    // companion_.held until the reel stops.
    void companionRoulette();
    bool companionRouletteSpinning() const;
    bool tickCompanionRoulette(float dt);
    // Pobierania (src/app/downloads.cpp): the games with an install in progress and their rows.
    std::vector<Game> collectDownloads(std::vector<downloads_ui::Row>& rows) const;
    std::vector<Game> downloadRows(std::vector<downloads_ui::Row>& rows) const; // With this session's finished ones and each row's buttons.
    void downloadButtons(const Game& game, downloads_ui::Row& row) const;
    void downloadAct(size_t index, downloads_ui::Act act);
    const Game* installedCopy(const Game& game) const;
    int downloadsMoving() const;
    void openDownloads();
    void refreshDownloads();
    void requestDownloadsArt();
    void tickDownloadBars(float dt, bool& needs_paint); // Pobierania: the bars ease to their share.
    bool sampleDownloadTelemetry(uint64_t now_ms, bool force = false);
    void refreshDownloadStorage(uint64_t now_ms, bool force = false);
    void requestDownloadArt(const Game& game);
    void requestInstallArt();
    uint64_t install_art_at_ = 0;
    void pollDownloadArt();
    void onDownloadArt(std::unique_ptr<DownloadArtMessage> message);
    download_art::Target downloadArtTarget(const Game& game) const;
    void downloadsMove(int amount);
    void downloadsSide(int amount); // Left/right: the row's buttons, then Back (or drive switcher).
    void downloadsCycleStorage(int delta);
    bool downloadsHasMultipleDrives() const;
    void downloadsAccept();
    void downloadsClick(float x, float y);
    bool downloadsHover(float x, float y) const;
    bool artworkOpen() const { return screen_ == ScreenMode::artwork; }
    void artworkMove(int horizontal, int vertical);
    void artworkAccept();
    void artworkPage(int amount);
    // Metro home: LB/RB, Page Up/Down move a whole page (and keep each page's focused tile).
    void homePage(int amount);
    void artworkWheel(float mouse_x, int amount);
    void deviceWheel(float mouse_x, int amount);
    void resize();
    void tick();
    void navigate(int amount, bool edge_menu = true);
    // Details: one step by screen position (top row, button column, info column) instead of action index.
    void detailsMove(int dx, int dy);
    void wheel(int amount, float mouse_x = -1); // Mouse wheel on card screens; optional client coordinate.
    void changeCategory(int amount);
    bool quickOpen() const { return quick_open_; }
    void openQuick();
    void closeQuick();
    void quickBack(); // Esc / Backspace on the bar: its compact Kontrolery / Dźwięk menu first, then the bar.
    void quickMove(int amount);
    void quickFold(bool back);
    void quickAccept();
    uint32_t quickBarMask() const;
    // `escape`: the Esc key; on the home screen, with nothing left to close, it opens Zasilanie.
    void back(bool escape = false);
    void onCharacter(wchar_t character);
    // `repeated`: a held Backspace; it erases, but never closes a field or leaves a screen.
    void eraseSearchCharacter(bool repeated = false);
    // Text input goes to a search field: the search screen, Store, the library's own filter or a
    // plugin page's search field.
    bool searching() const { return screen_ == ScreenMode::search || screen_ == ScreenMode::store || libraryTyping() || pluginPageTyping() || companionTyping(); }
    bool libraryTyping() const { return screen_ == ScreenMode::library && library_controls_.typing(); }
    bool pluginPageTyping() const { return screen_ == ScreenMode::plugin_page && !plugin_drawer_active_ && !friends_open_ && plugin_page_.typing(); }
    bool pluginPageCanSearch() const { return screen_ == ScreenMode::plugin_page && !plugin_drawer_active_ && !friends_open_ && !plugin_page_.dialog && !plugin_page_.typing() && plugin_page_.hasSearch(); }
    void openPluginPageSearch();
    // Library screen: a typed character opens its search field (so A/D do not navigate there
    // and Space does not pick a game).
    bool libraryScreen() const { return screen_ == ScreenMode::library; }
    bool libraryCanSearch() const {
        return screen_ == ScreenMode::library && !libraryTyping() && !library_controls_.open() && topModal() == Modal::none &&
               !menu_open_ && !friends_open_ && !quick_open_ && !category_menu_open_ && !pending_launch_ && !power_menu_ && !exit_prompt_;
    }
    void openLibrarySearch();
    bool libraryTypeAhead() const;
    bool editingSecret() const;
    bool editingArtworkSearch() const { return artworkOpen() && artwork_state_.search_focus; }
    void clearArtworkQuery(); // "Wyczyść" / Delete in the artwork search field.
    void selectSecret();
    void pasteSecret();
    void eraseSecret();
    void retryStore();
    bool settingsOpen() const { return screen_ == ScreenMode::settings; }
    void openSettingsSearch(); // F3, Ctrl+F or Y in Settings (src/app/settings_search.cpp).
    bool gogInstallOpen() const { return gog_install_ui_.open; }
    bool recompOpen() const { return recomps_.ui.open; }
    // Konfiguracja emulacji (src/app/emulator_setup.cpp): the wizard's card.
    bool emuSetupOpen() const { return emu_setup_.ui.open; }
    bool installCardOpen() const { return recompOpen() || emuSetupOpen(); }
    void openEmulatorSetup();
    void closeEmulatorSetup();
    void composeEmulatorSetup();
    recomps_ui::Layout emuSetupLayout() const;
    const emulators::Found* emuSetupFound(std::wstring_view id) const;
    bool emuSetupUses(std::wstring_view id) const;
    void emuSetupStep(launcher_state::EmulatorSetup::Step step);
    void emuSetupChoose(launcher_state::EmulatorSetup::Origin origin, std::filesystem::path roms);
    void emuSetupSearch(std::filesystem::path folder);
    void emuSetupFolder(bool search);
    void emuSetupRun();
    void emuSetupFinished(std::optional<emulator_setup::Result> result);
    void emuSetupAct(recomps_ui::Act act, int index);
    void emuSetupAccept();
    void emuSetupBack();
    void emuSetupKey(WPARAM key, bool repeated);
    void emuSetupClick(float x, float y);
    void emuSetupPointer(float x, float y);
    void emuSetupWheel(int rows);
    void gogInstallKey(WPARAM key, bool repeated);
    void settingsMove(int amount);
    void settingsAdjust(int amount);
    void settingsActivate();
    void settingsReorder(int amount);
    // LB/RB, PgUp/PgDn: reorder a collection, or the focused sound source's volume (5% steps).
    void settingsShoulder(int amount);
    // Kinowy / Przegląd: the category tab strip over the library (LB/RB, PgUp/PgDn, click).
    bool libraryTabsShown() const;
    void switchLibraryTab(int amount);
    bool jumpLibraryLetter(int direction); // A-Z quick jump in alphabetical TV library; shows frosted letter overlay.
    // The library's tab of every game (empty id) or of a shelf, in `view` (its own order and filters stay).
    bool showLibraryCategory(const std::string& id, library_view::View view);
    // Siatka's "Kolekcje jako kafle" (src/app/library_collections.cpp).
    struct BandTile { std::string id; std::wstring name; size_t count = 0; std::array<const Game*, 4> games{}; };
    bool libraryBandShown() const;
    bool libraryBandFocused() const;
    std::vector<BandTile> libraryBandTiles() const;
    int libraryBandHit(float x, float y) const;
    void libraryBandFocus(int index);
    void libraryBandMove(int amount);
    void libraryBandOpen(int index);
    bool libraryBandReturn();
    void requestBandArt();
    void libraryBandContext(ViewContext& context);
    // Katalog (src/app/library_catalog.cpp): the library's collections, stores and consoles as a list on the left.
    bool catalogShown() const;
    bool catalogFocused() const;
    const std::vector<catalog_layout::Entry>& catalogEntries() const;
    int catalogActive() const;
    void catalogFocus(int index);
    void catalogOpen(int index);
    bool catalogMove(int amount);
    void catalogEnter();
    void catalogStep(int amount);
    int catalogHit(float x, float y) const;
    bool catalogClick(float x, float y);
    bool catalogWheel(float x, float y, int amount);
    bool tickCatalog(float dt);
    void catalogContext(ViewContext& context);
    void keepLibraryView(library_view::View view);
    // Stores: every "menu" plugin shares one dock entry / desktop tool. Its page carries a tab strip (as the
    // library's) that switches between the plugins; with none it is a page saying so.
    void openStores();
    bool storesTile() const { return storeTabCount() > 0 && profileAllows(profiles::Action::stores); } // There are stores to open.
    void openSearch();
    bool storeTabsShown() const;
    int storeTabIndex() const;
    void switchStoreTab(int amount);
    bool storeTabClick(float x, float y);
    // The two built-in tabs before the plugins' (src/app/store_hub.cpp): Launchery and Promocje.
    int storeHubTabs() const;
    int storeTabCount() const;
    int storeTabOf(const std::string& owner) const;
    void openStoreTab(int tab);
    bool storeHubPage() const;
    void openStoreHub(int tab, bool refreshed = false);
    void storeHubRefresh();
    void storeHubReload();
    void storeHubDetect();
    void storeHubLoadPromos(bool refresh);
    void launchersCommand(const std::string& command);
    void promosCommand(const std::string& command, const std::wstring* query = nullptr);
    void storeHubTyped(); // The search field of a built-in tab was edited.
    std::pair<float, float> storeHubRoom(bool desktop, bool posters, bool wide = false) const; // A grid page's width and its smallest tile's.
    void storeHubAccept();
    // A launcher's card: the dialog a tile opens, with what can be done with it now (confirm: "Odinstalować?").
    void openLauncherCard(const std::string& id, bool confirm = false);
    void storeHubChoice(const std::string& choice);
    void storeHubUninstall(const launchers::Entry& entry, launchers::Removal removal);
    // The home screen's Launchery row (AppSettings::show_launchers): a tile per installed launcher.
    std::vector<Game> launcherTiles() const;
    void openLauncher(const std::string& id);
    void storeHubInstall(const launchers::Entry& entry, std::vector<launchers::Method> methods, std::filesystem::path prefix, bool new_prefix);
    void storeHubInstalled(const std::string& id, const launcher_install::Result& result);
    void pollStoreHub();
    void arrangeStoreHub();
    void requestStoreHubArt();
    plugin_ui::Page launchersPage() const;
    // Recompy (src/app/recomps.cpp): the tab, one game's screen with its installer, and the installations.
    recomp::State& recompState();
    std::filesystem::path recompRoot();
    void recompEnvironment(const std::string& entry, GameAction& action);
    void recompRegister(recomp::Installed& game);
    const Game* recompLibraryGame(const recomp::Installed& game, const std::string& pack) const;
    bool recompRunning(const recomp::Installed& game) const;
    void recompPlay(const std::string& id, const std::string& pack);
    void recompsLoad(bool refresh);
    plugin_ui::Page recompsPage();
    void recompTile(plugin_ui::Row& row, const recomp::Installed* installed, const recomp::App* app) const;
    void recompsTiles();
    void recompsCommand(const std::string& command, const std::wstring* query);
    void recompsTyped();
    void recompsAccept(const plugin_ui::Row& row);
    void pollRecomps();
    void requestRecompArt();
    std::optional<recomp::App> recompApp(const std::string& id);
    std::shared_ptr<const recomp::Catalog> recompCatalog(const std::string& id) const; // The list a game is on.
    // RomM (src/app/romm.cpp): the player's own ROM server, a tab of the Stores and a page of Emulacja.
    romm::Services rommServices() const { return romm_services_ ? romm_services_() : romm::systemServices(); }
    void rommRead();
    void rommConnect(const std::wstring& address, const std::string& code);
    void rommDisconnect();
    void rommLoad(bool refresh);
    void rommLook();
    std::filesystem::path rommFolder(const romm::Platform& platform) const; // Its games' folder here; empty: no place for them.
    const Game* rommLocal(const romm::Rom& rom) const;                       // The same game in the library.
    plugin_ui::Page rommPage();
    void rommTile(plugin_ui::Row& row, const romm::Rom& rom) const;
    void rommTiles();
    void rommCommand(const std::string& command, const std::wstring* query);
    void rommAccept(const plugin_ui::Row& row);
    void rommDownload(int64_t id);
    void rommCancel(int64_t id);
    void rommPump();
    void rommFinished(uint32_t number, romm::Error error);
    void pollRomm();
    // The battery and the Wi-Fi among the hints of the home screen (device_status.cpp).
    void buttonHints(ViewContext& context) const;
    bool deviceStatusWanted() const;
    void tickDeviceStatus();
    void deviceStatusHints(std::vector<InputHint>& hints) const;
    // A console's or store's tile opened in its own row (home_inside.cpp).
    bool homeInsideOpen() const;
    std::vector<Game> homeInsideGames(const Game& tile) const;
    bool homeInsideApply();
    bool homeInsideEnter(GameKind kind, const std::wstring& platform, GameSource source);
    void homeInsideRestore();
    bool homeInsideLeave();
    void homeInsideShow(size_t category, size_t tile);
    // The phone's further screens (phone_more.cpp).
    struct PhoneGlance { std::vector<glance::OwnedGame> games; glance::Get get; bool english = false; i18n::Language language{}; };
    int phoneLivePort() const; // phone_live_pages.cpp; 0: no such server.
    const AppSettings& settingsForPhone() const { return settings_; }
    bool phoneHer() const;
    std::optional<PhoneGlance> phoneGlance(int section) const;
    std::optional<screenshots::ScanOptions> phoneShotOptions() const;
    std::vector<std::string> phoneSeen(const std::vector<std::string>& keys) const; // Those of games the phone may see.
    static SteamAchievements achievementsOnDisk(uint64_t account, uint32_t app_id); // side_panel_game.cpp; a worker.
    static void likeliestFirst(SteamAchievements& list); // Left to do first, the likeliest first.
    SteamAchievements phoneKnownAchievements(const Game& game, uint32_t& app_id, uint64_t& account) const;
    std::optional<json::Value> phoneFriends();
    std::optional<FriendInfo> phoneFriend(uint64_t id) const;
    bool phoneJoinFriend(uint64_t id);
    std::optional<json::Value> phoneChat(uint64_t id);
    bool phoneSay(uint64_t id, const std::wstring& words);
    static bool stepSystemVolume(float by);
    std::function<bool(float)> phone_volume_ = &Launcher::stepSystemVolume; // Tests: no system audio.
    // launchme on the phone (phone.cpp): what the page asks for, all on the UI thread, and its settings.
    bool phoneAllowed() const;
    std::optional<Game> phoneGame(const std::string& id) const; // One the phone may see.
    json::Value phoneTile(const Game& game) const;
    json::Value phoneNow(const std::string& ticket) const;
    json::Value phoneLibrary(const std::string& list, const std::wstring& query) const;
    json::Value phoneDetails(const std::string& id) const;
    bool phoneAct(const std::string& what, const std::string& id);
    bool phonePress(const std::string& name);
    bool phoneType(const std::wstring& typed, bool enter);
    void phoneSave();
    void phoneJoined();
    void phoneSync(); // Starts or stops the server as Settings and the profile say.
    void phoneShowPin();
    void pollPhone();
    void phoneSettingsRows();
    // System → Osiągnięcia (src/app/achievement_settings.cpp).
    void achievementSettingsRows();
    bool achievementSettingsToggle(const settings_ui::Row& row); // False: not one of its switches.
    bool achievementSourceHere(settings_ui::Id id) const;
    bool phoneSettingsActivate(const settings_ui::Row& row);
    void rommSettingsRows();
    bool rommSettingsActivate(const settings_ui::Row& row);
    // Switch, macOS (src/app/nxnative.cpp): nxnative's games, in Recompy's screen.
    static bool switchGame(const std::string& id);
    void switchLoad(bool refresh);
    void switchFound(const std::vector<nxnative::Found>& found);
    plugin_ui::Page switchPage();
    void switchGamePage(const recomp::App& app, const recomp::Installed* installed, bool working, bool waiting);
    void switchNeeds();
    static std::vector<std::pair<std::wstring, std::wstring>> switchTexts(const std::wstring& name);
    void switchArt();
    void switchScan();
    void switchFolder();
    void switchSettingsOpen();
    void switchSettingsRows();
    void switchSettingsMove(int index, int direction);
    void switchSettingsSave();
    std::filesystem::path switchBundle(const std::string& id);
    static std::pair<std::wstring, std::wstring> switchInput(const std::string& id, const recomp::App& app);
    static std::pair<std::wstring, std::wstring> switchOption(const std::string& id);
    static std::wstring switchPhase(recomp::Phase phase);
    void openRecomp(const std::string& id);
    void closeRecomp();
    void composeRecomp();
    recomps_ui::Layout recompLayout() const;
    void recompStage(recomps_ui::Stage stage);
    void recompSetup();
    void recompGive(std::vector<std::pair<std::string, std::filesystem::path>> files);
    void recompDrop(const std::vector<std::filesystem::path>& files);
    void recompPick(int index);
    void recompStart(bool with_files);
    void recompPump();
    std::vector<const recomp::App*> recompUpdates() const; // Installed ports with a newer release that needs nothing from the player.
    void recompUpdateAll();
    void recompFinished(uint32_t number, recomp::Outcome outcome);
    void recompCancel(const std::string& id);
    void recompUninstall(const std::string& id);
    void recompAct(recomps_ui::Act act, int index);
    void recompAccept();
    void recompBack();
    void recompKey(WPARAM key, bool repeated);
    void recompClick(float x, float y);
    void recompPointer(float x, float y);
    void recompWheel(int rows);
    plugin_ui::Page promosPage();
    bool gridBackHit(float x, float y) const;
    void settingsWheel(float mouse_x, float mouse_y, int amount);
    void mouseMove(float mouse_x, float mouse_y);
    void mouseLeave();
    void pointerUp(bool cancelled = false);
    void saveSettings();
    // Ctrl+H: the hidden and private games as one more category at the bottom (every layout).
    void togglePrivateCategory();
    bool categoryMenuOpen() const { return category_menu_open_; }
    void categoryMenuMove(int amount);
    void categoryMenuHorizontal(int amount, bool repeated); // Keyboard Left/Right (also A/D).
    void scrollCategoryMenu(int amount);
    void categoryMenuAccept();
    void closeCategoryMenu();
    bool overCategoryMenu(float mouse_x) const;
    void tabDown(bool repeated);
    void tabUp();
    void cancelTabHold();
    // Keyboard Home mirrors the pad Guide/PS button: short = menu, hold = power.
    void homeDown(bool repeated);
    void homeUp();
    bool powerMenuOpen() const { return power_menu_.has_value(); }
    bool promptHasBody() const {
        return prompt_kind_ == PromptKind::uninstall || prompt_kind_ == PromptKind::uninstall_prefix ||
               prompt_kind_ == PromptKind::remove || prompt_kind_ == PromptKind::forget_search ||
               prompt_kind_ == PromptKind::exclude || prompt_kind_ == PromptKind::delete_collection ||
               prompt_kind_ == PromptKind::blocking_games || prompt_kind_ == PromptKind::dualsense_bt || prompt_kind_ == PromptKind::steam_controller ||
               prompt_kind_ == PromptKind::cloud_saves || prompt_kind_ == PromptKind::fullscreen
#ifndef _WIN32
               || prompt_kind_ == PromptKind::steam_game_save
#endif
               ;
    }
    void powerMenuKey(WPARAM key, bool repeated);
    // Right drawer (src/app/friends.cpp): dashboard tiles, the Steam friends list inside it.
    bool friendsOpen() const { return friends_open_; }
    // X / Delete on the drawer's tiles: organizing, a widget to Nieaktywne and back; else the media widget's next track.
    bool dashboardSecondary();
    void closeFriends();
    // Back: from the friends list to the tiles, from the tiles closes the drawer.
    void friendsBack();
    void scrollFriends(int amount);
    void friendsMove(int amount); // Vertical: list rows or tile rows.
    void friendsAccept();         // A/Enter/Space: activate the tile or chat with the friend.
    void friendsChat();
    bool friendsJoinFocused(); // X / J: into the chosen friend's game.
    bool overFriends(float mouse_x) const;
    // Where the friends list and the conversation are: the drawer at the right edge, or the desktop
    // window's Znajomi page in the library's place (origin: the page's corner; list at 0, chat beside).
    struct FriendsFrame {
        bool docked = false;
        float origin_x = 0, origin_y = 0, height = 900, list_left = 0;
        friend_chat::Layout chat;
    };
    FriendsFrame friendsFrame() const;
    // The pointer in the friends layer's own units: the docked page's (origin at its corner) or the drawer's.
    std::pair<float, float> friendsPoint(float mouse_x, float mouse_y) const;
    bool friendsDocked() const; // The Znajomi page (desktop window, from the sidebar) rather than the drawer.
    bool friends_docked_ = false;
    void enterDown(bool repeated);
    void enterUp();
    void cancelEnterHold();
    bool acceptHoldsForMenu() const;
    // On-screen keyboard for the pad (src/app/keyboard.cpp).
    bool keyboardOpen() const { return keyboard_.open; }
    // Keys or the mouse: a text field reached from them does not open the keyboard by itself.
    void noteDesktopInput() { pad_input_ = false; }
    void autoKeyboard(); // A field entered from the pad shows the keyboard (tick()).
    size_t keyboardPreviewCaret() const; // Insertion point within keyboardPreview().
    bool textFieldActive() const;
    void openKeyboard();
    void closeKeyboard();
    void keyboardMove(int dx, int dy);
    void keyboardPress(const osk::Key& key);
    void keyboardBackspace();
    void keyboardDone();
    void keyboardCaret(int amount);
    std::wstring keyboardPreview() const;
    bool keyboardClick(float x, float y); // Logical coordinates; true when the keyboard took it.
    bool menuOpen() const { return menu_open_; }
    // Menu gry: beside the cover (0), the large window (1), a column from the right with the same rows (2).
    int menuLook() const { return settings_.menu_side ? 2 : settings_.menu_dialog ? 1 : 0; }
    void setMenuLook(int look) { settings_.menu_side = look == 2; settings_.menu_dialog = look != 0; }
    bool menuDialog() const { return (settings_.menu_dialog || settings_.menu_side || !tile_menu_.empty()) && !desktop_mode_; } // Every TV screen's game menu (home, Szczegóły, libraries).
    void menuMove(int amount);
    void menuAccept();
    void openContextMenu();
    void contextClick(float mouse_x, float mouse_y);
    void dismissMenu();
    void launch();
    // Picking the focused card (Enter, A, Space, double click): a game's details when Appearance →
    // "Domyślna akcja gry" asks for them, otherwise launch() (launch/install, tiles, dialogs).
    void accept();
    void click(float mouse_x, float mouse_y, bool double_click);
    bool hoverButton(float mouse_x, float mouse_y) const;
    void toggleFullscreen();
    void focusRegained();
    // Windows is ending the session (WM_QUERYENDSESSION/WM_ENDSESSION): play time, places and
    // settings reach the disk now, because the process ends without running ~Launcher.
    void saveSessionState();
    // Resolution, monitor layout or DPI changed: full-screen Tryb TV covers its monitor again.
    void displayChanged();
    void applyScheme(); // Dark or light, by this mode's setting or the system (src/app/desktop_window.cpp).
    bool coversMonitor() const { return !desktop_mode_ && fullscreen_; }
    void placeOnTvMonitor();  // Start: the monitor Tryb TV covered last, when it is connected.
    void rememberTvMonitor();
    bool applyAutostart(bool enabled);
    // Back from sleep/hibernation: audio output and pads are found again.
    void resumedFromSleep();
    // GUID_CONSOLE_DISPLAY_STATE: the screen Windows switched off (or back on).
    void displayPower(bool on) { display_off_ = !on; if (on && hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    bool displayOff() const { return display_off_; }
    bool display_off_ = false;
    void paint(bool overlay = false);
    // Paints follow the frame clock. A WM_PAINT between two frames (a decoded image, a wheel
    // notch, an arrived cover) is folded into the next frame instead of presenting an extra,
    // unpaced one: those starved the frame loop and showed the same scroll position twice.
    // deferPaint(): true when the next frame will paint (the caller validates the window);
    // false inside updateFrame(), while moving/sizing, or when frames stopped (modal loops).
    bool deferPaint();
    // After tick(): paints now if anything asked for a paint since the last frame.
    void updateFrame();
    void sizeMove(bool active) { size_move_ = active; }
    static constexpr UINT_PTR guide_timer = 0x4C47;
    static constexpr UINT_PTR foreground_scan_timer = 0x4C48;
    static constexpr UINT_PTR awake_timer = 0x4C49; // Every half minute: a download that began or ended by itself.
    // A running game keeps the computer and its screen awake, a moving download the computer.
    void updateAwake();
    static constexpr int guide_hotkey = 0x4C47;
    static constexpr int screenshot_hotkey = 0x4C49;
    // EVENT_SYSTEM_FOREGROUND from the WinEvent hook (main.cpp): another program's `window` came to
    // the front. A game may have started; returnFromGame also learns when that window arrived.
    void foregroundChanged(HWND window);
    void foregroundScanDue();
    void pollGuideInput();
    void toggleGameOverlay(bool widgets_first = false);
    void guideKeyboardHotkey();
    bool gameOverlayOpen() const { return overlay_target_.has_value(); }
    HWND frameWindow() const { return gameOverlayOpen() && game_overlay_ ? game_overlay_->handle() : hwnd_; }
    void togglePerformance();
    void toggleLauncherFps();
    void noteUserInput();
    bool homeUntouched() const; // Before the first key, click or pad press, on the home's first row.
    // Start-up: the libraries come in one after another (Steam, GOG, Epic, the PC stores, ROMs) and
    // re-sort Ostatnio grane. The tiles wait (the loading state) until they are all in, at most
    // startup_hold_ms after the first cards or until the first input, then enter once.
    bool startupHold();
    static constexpr ULONGLONG startup_hold_ms = 2000;
    bool startup_hold_ = true;
    ULONGLONG startup_hold_until_ = 0;
    bool identifyOpen() const { return identify_state_.open; }
    void identifyKey(WPARAM key, bool repeated);
    void onRatings(std::unique_ptr<RatingsMessage> message);
    void onVideo(std::unique_ptr<VideoMessage> message);
    void onScreenScraperTest(std::unique_ptr<ScreenScraperTestMessage> message);
    void onVideoMove(std::unique_ptr<VideoMoveMessage> message);
    void onCacheCompacted(std::unique_ptr<CacheCompactedMessage> message);
    void identifySwitchSource(); // The provider: Wszyscy dostawcy → RAWG → ScreenScraper (emulated games).
    void identifyManual();       // "Dopasuj ręcznie": the title, provider and list.
    void pollIdentifyAccept();   // The automatic match, once the dialog has shown for 3 s.
    void identifySetSource(identify_ui::State::Source source);
    void identifyToggleMenu();   // The provider dropdown.
    void identifyPickProvider(int index);
    void identifyApplyText(metadata_sources::Offer offer); // By value: it closes the dialog, whose state may hold the offer.
    void testScreenScraper();  // Settings → ScreenScraper → "Sprawdź połączenie" (ssuserInfos.php).
    void clearScreenScraper(); // "Wyczyść dane ScreenScraper": identifications and pauses.
    void applyEmulationNames(); // emulation_names: ES-DE/ScreenScraper titles on emulated shortcuts.
    void onIdentify(std::unique_ptr<IdentifyMessage> message);
    // Saves an identification (ScreenScraper's `picked`, else RAWG's `rawg_id`) on a worker; identifyApplied takes it in.
    void startIdentification(const Game& game, uint32_t rawg_id, std::optional<screenscraper::GameInfo> picked);
    void identifyApplied(const Game& game, IdentifyMessage& message);
    void identifiedTitle(const Game& game, const std::wstring& name); // The identified name shows (its title in Edytuj metadane if need be).
    void focusLibraryControls();
    void setFrameRate(int target, int refresh) { target_hz_ = target; refresh_hz_ = refresh; }
    // The frame clock's bound for this launcher's ticks (FrameClock::limit): fewer wake-ups while
    // the screen stands still or a game is in front. Input is answered at the full rate at once.
    int frameLimit() const {
        return !background_mode_ && std::chrono::steady_clock::now() - last_input_ < std::chrono::milliseconds(500) ? 240 : frame_limit_;
    }
    bool bootVideoActive() const { return !boot_video_pending_.empty() || boot_video_playing_ || boot_logo_seconds_ >= 0; }
    // Keys, clicks and the pad only end it; once the screen comes out of the logo's black they are that screen's.
    bool bootInputHeld() const { return bootVideoActive() && !(boot_logo_seconds_ >= 0 && boot_logo_opened_); }
    void startBootLogo(bool preview = false);
    void tickBootLogo();
    bool bootVideoVisible() const { return bootVideoActive() || boot_video_alpha_ > 0.001f; }
    void dismissBootVideo();
    bool emulationIntroActive() const { return emulation_intro_active_; }
    bool emulationIntroVisible() const { return emulation_intro_active_ || emulation_intro_alpha_ > 0.001f; }
    bool dismissEmulationIntro(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
#ifdef _WIN32
    void controllerDeviceChanged(HANDLE device) { controller_input_.deviceChanged(device); controller_rescan_->request(); }
#endif
    // WM_DEVICECHANGE: a device arrived or left (a Bluetooth headset, a pad Raw Input misses).
    void devicesChanged() { controller_rescan_->request(); headphones_rescan_->request(); noteFrozenDevicesChanged(); }
    bool devicesOpen() const { return screen_ == ScreenMode::devices; }
    // Dźwięk systemowy: the focus rests on a volume slider (Left/Right change the volume).
    bool volumeSliderFocused() const {
        return devicesOpen() && device_state_.panel == devices::Panel::audio && device_state_.selected >= 0 &&
            device_state_.selected < static_cast<int>(device_state_.rows.size()) &&
            device_state_.rows[device_state_.selected].kind == device_ui::Kind::volume;
    }
#ifdef _WIN32
    void rawControllerInput(HRAWINPUT input) { controller_input_.rawInput(input); }
#endif
    // Experimental quick resume (src/app/quick_resume.cpp).
    // WM_CLOSE: true while confirming suspended games or playing the exit animation.
    bool requestClose();
    bool closing() const { return closing_; }
    bool exitPromptOpen() const { return exit_prompt_.has_value(); }
    void exitPromptKey(WPARAM key, bool repeated);
    // First-run walkthrough (src/app/tour.cpp): while open it takes every key, click and pad button.
    bool tourOpen() const { return tour_.open; }
    void tourKey(WPARAM key, bool repeated);
    // Modal layers (src/app/input.cpp), topmost first: the order Renderer::paint draws them in, the
    // exit prompt over the power menu over the walkthrough … the GOG/Epic installer lowest. The
    // topmost open one takes keys, pad buttons, the wheel and clicks before any screen, drawer or
    // menu. The on-screen keyboard is not a layer: it types into the field of the layer beneath.
    enum class Modal { none, exit_prompt, power_menu, sign_in, tour, file_browser, library_dialog, custom_editor, bulk_covers, dualsense_setup, identify, gog_install, recomp, emulator_setup, companion_picker,
                       whats_new, profile, notifications, metadata, aurelia, theme_studio, game_manual, stream_dialog };
    Modal topModal() const;
    // The topmost of the dialogs under the walkthrough (file picker … installer): Back and typed
    // characters reach it even under the exit prompt or the power menu.
    Modal topDialog() const;
    // A key while a layer is open goes to that layer's handler (true). False: no layer is open, or
    // Home is the Guide gesture there.
    // The interface sounds' runs (navigation_sound.hpp): an arrow or page key goes down or up; 0: focus lost.
    void soundKey(WPARAM key, bool down);
    bool modalKey(WPARAM key, bool repeated);
    // Keyboard Home acts as the pad's Guide button (homeDown) unless a field or a dialog uses it.
    bool homeKeyIsGuide() const;
    // Logoff, shutdown, launcher exit or the feature turned off: games must not stay suspended.
    void resumeFrozenGames();
    // Desktop mode (src/app/desktop.cpp, desktop_window.cpp; src/ui/desktop_view.hpp): the windowed
    // library for the mouse. The console layouts are Tryb TV. desktopActive(): its library is shown
    // (Settings, Glance, Szczegóły… stay the TV screens, inside the window).
    bool desktopMode() const { return desktop_mode_; }
    bool desktopActive() const { return desktop_mode_ && screen_ == ScreenMode::shelves; }
    void setDesktopMode(bool desktop);
    bool startMaximized() const { return desktop_mode_ && settings_.desktop_maximized; }
    void claimStartupForeground(); // Tryb TV started with Windows: takes the screen (game_sessions.cpp).
    // The taskbar's Jump List (src/app/jump_list.cpp): a picked entry's command ("launch:<hex key>",
    // "settings", "tv"), from this process's arguments or a second one (WM_COPYDATA).
    // "play:<hex key>" (Linux: Launchme's shortcut in Steam) launches it too, and the process that
    // sent it waits until the game's session ends: finishedPlays() lists those commands once.
    void jumpCommand(const std::wstring& command);
    std::vector<std::string> finishedPlays();
    // The window's own top bar (WM_NCCALCSIZE, WM_NCHITTEST in main.cpp): client pixels → HTCAPTION
    // over its empty parts, HTMAXBUTTON over maximize (Windows 11 snap layouts), else HTCLIENT.
    LRESULT desktopNonClientHit(int x, int y) const;
    void desktopMaximizeHover(bool hover);
    void desktopMaximizePress(bool down);
    void windowPlacementChanged();
    void windowActivated(bool active, HWND other = nullptr); // other: the window the focus goes to or comes from.
    void followWindow(); // The window moved or was sized: a page docked in it (Discord) goes along.
    void minimumWindowSize(MINMAXINFO& info) const;
    void dropFiles(HDROP drop);
    // Keys, the pointer and the wheel while the desktop library is shown; false: not handled.
    bool desktopKey(WPARAM key, bool repeated);
    void desktopPointerUp(float mouse_x, float mouse_y);
    bool desktopWheel(float mouse_x, float mouse_y, int delta, bool control);
    LPCWSTR desktopCursor(float mouse_x, float mouse_y) const; // nullptr: the usual cursor.
    // Urządzenia, kadrowanie and plugin pages inside a desktop sheet (desktop_settings.cpp): client
    // pixels → their canvas's pixels (unchanged elsewhere).
    bool desktopEmbedded() const;
    bool desktopStorePage() const;
    void desktopEmbedMap(float& mouse_x, float& mouse_y) const;
    // "Chowaj do zasobnika podczas gry" (src/app/tray.cpp): once a game started here is confirmed
    // running, the window leaves the taskbar and Alt+Tab and an icon in the notification area stands
    // in for it. The last game's end, the icon, a second instance or Guide bring it back.
    // "Zamknięcie okna chowa do zasobnika": the icon stays while the launcher runs, and closing the
    // window hides it there (only the icon, a second instance or Guide bring it back).
    static constexpr UINT tray_message = WM_APP + 60; // The icon's callback (worker messages use 1…42).
    void trayIconEvent(WPARAM wparam, LPARAM lparam);
    void taskbarCreated(); // Explorer restarted: the icon is added again.
    bool inTray() const { return in_tray_; }
    void showFromTray() { leaveTray(); } // Shown again (a second instance's request); focus is the caller's.
    // --minimized (started with the system) with "Zamknięcie okna chowa do zasobnika": the desktop window
    // starts hidden in the tray instead of minimized. False: shown as before (Tryb TV, no tray).
    bool startInTray();

