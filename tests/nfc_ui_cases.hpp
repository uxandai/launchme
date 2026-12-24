// Included after LauncherUiTest: Opcje uruchamiania → NFC. Verifies the NFC tab after Skrypty /
// Mody in Tryb TV and desktop mode, reader state updates, pairing a tag UID, moving a tag between
// games, unbinding, launching a game on tap, and suspending a running game on card removal when
// Quick Resume and nfc_suspend are enabled. Captures: nfc-*.png.

int LauncherUiTest::nfcCartridges(HWND window) {
    using custom_game_ui::Item;
    namespace ui = custom_game_ui;
    Launcher app;
    app.hwnd_ = window;
    dispatched.clear();
    app.execute_ = fakeExecute;
    app.settings_.launch_animation = false;
    app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.boundary_feedback_ = [] {};
    app.steam_executable_ = [] { return std::filesystem::path(L"C:\\Steam\\steam.exe"); };
    if (!app.renderer_.initialize(window)) return 24100;

    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        if (!count || count >= 4096) { app.paint(); return true; }
        std::filesystem::create_directories(folder);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };

    const auto root = userConfigDirectory() / L"nfc-fixture";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    const auto install = root / L"steamapps" / L"common" / L"Chrono";
    std::filesystem::create_directories(install, ec);
    { std::ofstream(install / L"chrono.exe", std::ios::binary) << "MZ"; }

    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    Game first{24101, L"Chrono Trigger"}; first.kind = GameKind::steam; first.installed = true; first.install_directory = install; first.last_played = 200;
    Game second{24102, L"Hollow Knight"}; second.kind = GameKind::steam; second.installed = true; second.last_played = 100;
    library->games.push_back(first);
    library->games.push_back(second);
    app.onLibrary(std::move(library));

    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.showCategory(0);
    settle();

    const auto key1 = gameKey(first);
    const auto key2 = gameKey(second);
    auto& editor = app.custom_editor_;

    // 1. Tryb TV: Właściwości gry shows Gra, Media, Uruchamianie, Pliki i dodatki.
    app.openLaunchEditor(first);
    if (!app.customEditorOpen() || !editor.nfc_offered || !editor.music_offered || editor.tabCount() != 4 + (editor.mods_offered ? 1 : 0)) return 24101; // Mody: Windows.
    // Step to Pliki i dodatki (the last tab).
    app.customEditorTab(ui::Tab::extras);
    if (!editor.extras() || editor.nfc() || editor.nfcCount() || editor.focus != Item::tab_extras) return 24102; // No reader, no card: nothing about cards.
    if (!editor.nfc_reader.empty() || !editor.nfc_uid.empty() || editor.nfc_pairing) return 24103;

    // Reader connects.
    app.onNfcEvent({nfc::Event::Kind::reader_changed, {}, L"ACS ACR122 0"});
    if (editor.nfc_reader != L"ACS ACR122 0" || editor.nfcCount() != 1) return 24104;
    // Down enters its content, then Tab reaches nfc_bind ("Powiąż kartę").
    app.customEditorKey(VK_DOWN, false);
    for (int i = 0; i < 30 && editor.focus != Item::nfc_bind; ++i) app.customEditorKey(VK_TAB, false);
    if (editor.focus != Item::nfc_bind) return 24105;
    if (!capture(L"nfc-tv-unbound.png")) return 24106;

    // Start pairing, then tap card: binds UID without launching the game.
    app.customEditorAccept();
    if (!editor.nfc_pairing || !app.nfc_.pairing) return 24107;
    app.onNfcEvent({nfc::Event::Kind::card_present, "04:a2:3f:11:9b:5c:80", L"ACS ACR122 0"});
    if (editor.nfc_pairing || app.nfc_.pairing) return 24108;
    if (editor.nfc_uid != L"04:A2:3F:11:9B:5C:80" || app.nfcTagForGame(key1) != "04:A2:3F:11:9B:5C:80") return 24109;
    if (!dispatched.empty() || editor.nfcCount() != 2 || std::wstring(editor.sections().back().title) != tr(L"Karta NFC")) return 24110;

    // Tab to suspend-on-remove switch and toggle it on.
    app.customEditorKey(VK_TAB, false);
    if (editor.focus != Item::nfc_suspend) return 24111;
    app.customEditorAccept();
    if (!editor.nfc_suspend || (app.launchFlags(first) & launch_flag::nfc_suspend) == 0) return 24112;
    // Left of nfc_bind: nfc_unbind ("Odepnij").
    app.customEditorFocus(Item::nfc_bind);
    app.customEditorKey(VK_LEFT, false);
    if (editor.focus != Item::nfc_unbind) return 24113;
    if (!capture(L"nfc-tv-bound.png")) return 24114;

    // Save keeps launch_flag::nfc_suspend intact.
    app.customEditorSave();
    if (app.customEditorOpen() || (app.launchFlags(first) & launch_flag::nfc_suspend) == 0) return 24115;

    // Badge "NFC" appears in TV details and desktop pane/details while bound (even if mod_badges is off).
    const auto badges = app.modBadges(first);
    if (!app.modBadgesShown(first) || std::find(badges.begin(), badges.end(), L"NFC") == badges.end()) return 24125;
    app.settings_.mod_badges = false;
    if (!app.modBadgesShown(first) || app.modBadges(first) != std::vector<GameBadge>{L"NFC"}) return 24126;
    app.settings_.mod_badges = true;
    app.openDetails(first);
    settle();
    if (!capture(L"nfc-tv-details-badge.png")) return 24127;
    app.back();
    settle();

    // 2. Desktop mode: pane and details show the NFC badge, then open editor and unbind.
    app.setDesktopMode(true);
    settle();
    if (!capture(L"nfc-desktop-pane-badge.png")) return 24128;
    app.openDetails(first);
    settle();
    if (!capture(L"nfc-desktop-details-badge.png")) return 24129;
    app.back();
    settle();
    app.openLaunchEditor(first);
    app.customEditorTab(ui::Tab::extras);
    if (!editor.nfc() || editor.nfc_uid != L"04:A2:3F:11:9B:5C:80") return 24116;
    if (!capture(L"nfc-desktop-bound.png")) return 24117;
    app.nfcPanelUnbind();
    if (!editor.nfc_uid.empty() || !app.nfcTagForGame(key1).empty()) return 24118;
    // Unbound game with only nfc_suspend set must not show an empty badge line.
    if (app.modBadgesShown(first) || !app.modBadges(first).empty()) return 24130;
    app.closeCustomEditor();

    // 3. Re-bind tag to first, then move same tag to second (must unbind from first).
    app.nfcBind(key1, "04:A2:3F:11:9B:5C:80");
    app.openLaunchEditor(second); // No install folder: no mods.
    if (!editor.nfc_offered || editor.mods_offered || !editor.music_offered || editor.tabCount() != 4) return 24119;
    app.customEditorTab(ui::Tab::extras);
    app.nfcPanelTogglePair();
    app.onNfcEvent({nfc::Event::Kind::card_present, "04:A2:3F:11:9B:5C:80", L"ACS ACR122 0"});
    if (!app.nfcTagForGame(key1).empty() || app.nfcTagForGame(key2) != "04:A2:3F:11:9B:5C:80") return 24120;
    if (editor.note.find(L"Chrono Trigger") == std::wstring::npos) return 24121;
    app.closeCustomEditor();

    // 4. Tap outside pairing launches the bound game (after clearing tap debounce).
    app.nfc_.last_tap_ms = 0;
    app.onNfcEvent({nfc::Event::Kind::card_present, "04:A2:3F:11:9B:5C:80", L"ACS ACR122 0"});
    if (!app.pending_launch_ || gameKey(app.pending_game_) != key2) return 24122;
    app.finishLaunch();
    if (dispatched.size() != 1) return 24123;

    // 5. Card removal suspends the running game when Quick Resume + nfc_suspend are enabled.
    app.settings_.quick_resume = true;
    app.setLaunchFlags(key2, launch_flag::nfc_suspend);
    int suspended = 0;
    app.quick_resume_.find = [](const Game&) { return std::vector<GameProcess>{{9001, 12345}}; };
    app.quick_resume_.suspend = [&](const std::vector<GameProcess>&) { ++suspended; return process_freeze::Result::ok; };
    app.quick_resume_.save = [](const std::filesystem::path&, const std::vector<FrozenGame>&) { return true; };
    app.frozen_state_readable_ = true;
    // Mark the launched session as confirmed running.
    if (auto it = app.game_sessions_.find(key2); it != app.game_sessions_.end())
        it->second.observe(GameActivity::running, GetTickCount64());
    app.onNfcEvent({nfc::Event::Kind::card_removed, "04:A2:3F:11:9B:5C:80", L"ACS ACR122 0"});
    if (suspended != 1 || app.sessionState(second) != SessionState::frozen) return 24124;

    // 6. The graphics card's profile, on the Launching tab once the program that keeps them is found.
    app.gpu_looked_ = true;
    for (const bool desktop : {false, true}) {
        app.setDesktopMode(desktop); settle();
        app.gpu_tool_ = {}; app.gpu_choices_.clear();
        app.openLaunchEditor(first);
        app.customEditorTab(ui::Tab::launch);
        const auto row = [&](ui::Option::Kind kind) {
            const auto at = std::find_if(editor.options.begin(), editor.options.end(), [&](const auto& option) { return option.kind == kind; });
            return at == editor.options.end() ? -1 : static_cast<int>(at - editor.options.begin());
        };
        if (row(ui::Option::Kind::gpu_profile) >= 0) return 24131;
        app.gpu_tool_ = {gpu_profiles::Kind::afterburner, install / L"MSIAfterburner.exe"};
        app.gpu_choices_ = gpu_profiles::fixedList(gpu_profiles::Kind::afterburner);
        app.launchChoicesGpu(editor); app.launchChoicesGpu(editor); // Once, however often it is told.
        const int during = row(ui::Option::Kind::gpu_profile), after = row(ui::Option::Kind::gpu_profile_after);
        if (during < 0 || after != during + 1 || std::count_if(editor.options.begin(), editor.options.end(), [](const auto& option) { return option.kind == ui::Option::Kind::gpu_profile; }) != 1) return 24132;
        app.customEditorDropdown(Item::option, during);
        if (editor.dropdown.items.size() != 6) return 24133;
        app.customEditorDropdownChoose(2);
        app.customEditorDropdown(Item::option, after); app.customEditorDropdownChoose(1);
        settle();
        if (!capture(desktop ? L"gpu-profile-desktop.png" : L"gpu-profile-tv.png")) return 24134;
        app.launchChoicesSave(key1);
        const auto saved = app.library_state_.gpu_profiles[key1];
        if (saved.during != "2" || saved.after != "1") return 24135;
        app.customEditorDropdown(Item::option, during); app.customEditorDropdownChoose(0);
        app.launchChoicesSave(key1);
        if (app.library_state_.gpu_profiles.contains(key1)) return 24136;
        app.closeCustomEditor();
    }

    std::filesystem::remove_all(root, ec);
    return 0;
}
