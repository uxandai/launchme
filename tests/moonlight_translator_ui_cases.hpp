// Included after LauncherUiTest: Moonlight client/host settings, gray Moonlight brand icon,
// combined Play/Moonlight button (TV Details & Desktop pane), expandable streaming dialog,
// and SDK 6 Screen Translator companion switch in Game Properties.
int LauncherUiTest::moonlightAndTranslator(HWND window) {
    Launcher app;
    app.settings_.home_top = AppSettings::HomeTop::categories;
    app.settings_.panel_combined = false;
    app.hwnd_ = window;
    app.execute_ = [](HWND, const GameAction&) -> INT_PTR { return 33; };
    app.boundary_feedback_ = [] {};
    if (!app.renderer_.initialize(window)) return 9100;

    // Seed two games (one installed, one uninstalled) so combined button is tested next to both Graj and Instaluj.
    Game g_installed;
    g_installed.source = GameSource::steam;
    g_installed.kind = GameKind::steam;
    g_installed.app_id = 1145350;
    g_installed.name = L"Hades II";
    g_installed.platform = L"PC";
    g_installed.installed = true;
    g_installed.play_action = GameAction{L"steam://rungameid/1145350"};

    Game g_uninstalled;
    g_uninstalled.source = GameSource::steam;
    g_uninstalled.kind = GameKind::steam;
    g_uninstalled.app_id = 1245620;
    g_uninstalled.name = L"ELDEN RING";
    g_uninstalled.platform = L"PC";
    g_uninstalled.installed = false;
    g_uninstalled.install_action = GameAction{L"steam://install/1245620"};

    auto library = std::make_unique<LibraryMessage>();
    library->account = 1;
    library->games = {g_installed, g_uninstalled};
    app.onLibrary(std::move(library));
    app.showCategory(0);

    const auto capturePng = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        app.screen_transition_ = 1.0f;
        app.launch_animation_started_.reset();
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };

    // 1. Settings → Integracje i AI: verify Moonlight tile exists (with gray brand mark) and capture PNG.
    app.openSettings();
    app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::companion));
    app.settings_state_.pages.clear();
    app.buildSettingsRows();
    if (!capturePng(L"moonlight-settings-integrations.png")) return 9101;

    // Open Moonlight subpage and toggle `moonlight_button` ON.
    app.openSettingsPage(settings_ui::Page::sunshine);
    app.settings_.moonlight_host = L"192.168.1.50";
    app.settings_.moonlight_host_mac = L"AA:BB:CC:DD:EE:FF";
    app.moonlight_.detect_override = [](const std::wstring&) {
        return moonlight::ClientInfo{std::filesystem::path(L"C:\\Program Files\\Moonlight Game Streaming\\Moonlight.exe"), {}};
    };
    app.buildSettingsRows();
    const auto findRow = [&](settings_ui::Id id) -> const settings_ui::Row* {
        for (const auto& r : app.settings_rows_) if (r.id == id) return &r;
        return nullptr;
    };
    if (!findRow(settings_ui::Id::moonlight_button) || !findRow(settings_ui::Id::sunshine_test) || !findRow(settings_ui::Id::sunshine_pair_pin))
        return 9102;
    if (!capturePng(L"moonlight-settings-page.png")) return 9103;

    // Before enabling: combined button must NOT appear.
    app.back();
    app.back();
    app.openDetails(g_uninstalled);
    if (app.streamDetailAction() >= 0) return 9104;

    // Enable combined Moonlight button.
    app.settings_.moonlight_button = true;
    if (app.streamDetailAction() < 0) return 9105;
    if (!capturePng(L"moonlight-combined-tv-install.png")) return 9106;

    // 2. Activate Moonlight segment on TV Details -> opens Modal::stream_dialog (compact).
    app.detail_action_ = app.streamDetailAction();
    app.accept();
    if (!app.streamDialogOpen() || app.topModal() != Launcher::Modal::stream_dialog) return 9107;
    if (app.moonlight_.dialog.expanded) return 9108;
    if (!capturePng(L"moonlight-dialog-compact.png")) return 9109;

    // 3. Expand streaming settings via keyboard (Right to "Ustawienia streamingu", Enter).
    app.modalKey(VK_RIGHT, false);
    if (app.moonlight_.dialog.focus != 1) return 9110;
    app.modalKey(VK_RETURN, false);
    if (!app.moonlight_.dialog.expanded || app.moonlight_.rows.size() < 10) return 9111;

    // Step resolution (row index 2 -> focus 5) and FPS (row index 3 -> focus 6) and toggle HDR (row index 8 -> focus 11).
    app.moonlight_.dialog.focus = 3 + 2; // resolution -> 720p -> 1080p -> 1440p
    app.modalKey(VK_RIGHT, false);
    app.modalKey(VK_RIGHT, false);
    app.modalKey(VK_RIGHT, false);
    if (app.moonlight_.dialog.settings.height != 1440) return 9112;
    app.moonlight_.dialog.focus = 3 + 3; // FPS: 60 -> 90 -> 120
    app.modalKey(VK_RIGHT, false);
    app.modalKey(VK_RIGHT, false);
    if (app.moonlight_.dialog.settings.fps != 120) return 9113;
    app.moonlight_.dialog.focus = 3 + 8; // HDR toggle ON
    app.modalKey(VK_RETURN, false);
    if (!app.moonlight_.dialog.settings.hdr) return 9114;
    if (!capturePng(L"moonlight-dialog-expanded.png")) return 9115;

    // 4. Launch stream with injectable override and verify CLI args + per-game override saved.
    std::vector<std::wstring> launched_args;
    app.moonlight_.launch_override = [&](const std::filesystem::path&, const std::vector<std::wstring>& args) {
        launched_args = args;
        return true;
    };
    app.moonlight_.dialog.focus = 0; // Streamuj teraz
    app.modalKey(VK_RETURN, false);
    if (app.streamDialogOpen()) return 9116;
    if (launched_args.empty() || launched_args.front() != L"stream") return 9117;
    if (std::find(launched_args.begin(), launched_args.end(), L"1440") == launched_args.end()) return 9118;
    if (std::find(launched_args.begin(), launched_args.end(), L"120") == launched_args.end()) return 9119;
    if (std::find(launched_args.begin(), launched_args.end(), L"--hdr") == launched_args.end()) return 9120;
    if (!app.settings_.moonlight_game_overrides.contains(gameKey(g_uninstalled))) return 9121;

    // 5. Desktop Mode combined Play / Moonlight button check + PNG.
    app.setDesktopMode(true);
    app.selected_ = 0;
    for (size_t i = 0; i < app.cards_.size(); ++i) {
        if (app.cards_[i].game.name == L"Hades II") { app.selected_ = i; break; }
    }
    const auto dlayout = app.desktopLayout();
    if (!dlayout.stream) return 9122;
    if (!capturePng(L"moonlight-combined-desktop.png")) return 9123;
    app.desktopActivate({desktop_ui::Target::pane_stream, 0});
    if (!app.streamDialogOpen() || app.moonlight_.dialog.game_name != L"Hades II") return 9124;
    app.closeStreamDialog();
    app.setDesktopMode(false);

    // 6. SDK 6 Screen Translator companion switch in Game Properties → Uruchamianie.
    plugins::Plugin tr_plugin;
    tr_plugin.enabled = true;
    tr_plugin.manifest.id = "launchme.translator";
    tr_plugin.manifest.sdk = 6;
    tr_plugin.manifest.host_translate = true;
    tr_plugin.manifest.name = {L"Tłumacz ekranu", L"Screen Translator"};
    plugins::Contribution comp;
    comp.id = "companion";
    comp.kind = "game_companion";
    comp.command = "translate";
    comp.title = {L"Tłumacz ekranu w grze", L"In-game Screen Translator"};
    tr_plugin.manifest.contributions.push_back(comp);
    app.plugins_.plugins.push_back(tr_plugin);

    app.openLaunchEditor(g_installed, custom_game_ui::Tab::launch);
    int comp_idx = -1;
    for (int i = 0; i < static_cast<int>(app.custom_editor_.options.size()); ++i) {
        if (app.custom_editor_.options[static_cast<size_t>(i)].kind == custom_game_ui::Option::Kind::plugin_companion &&
            app.custom_editor_.options[static_cast<size_t>(i)].plugin_id == "launchme.translator") {
            comp_idx = i;
            break;
        }
    }
    if (comp_idx < 0) return 9130;
    if (app.custom_editor_.options[static_cast<size_t>(comp_idx)].on) return 9131;
    app.customEditorOption(comp_idx);
    app.customEditorOptionAccept();
    if (!app.pluginCompanionEnabled(gameKey(g_installed), "launchme.translator")) return 9132;
    if (!capturePng(L"translator-game-properties.png")) return 9133;
    app.closeCustomEditor();

    return 0;
}
