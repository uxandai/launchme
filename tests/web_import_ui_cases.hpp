// Included after LauncherUiTest. EA and Battle.net libraries pasted from the store's website:
// Settings opens the browser (mock executor) and focuses the paste field; the worker's result
// is injected as its message, the scan result as the PC library message. No network, no client.
int LauncherUiTest::webImports(HWND window, bool exercise_browser) {
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 1900;
    app.settings_.show_uninstalled = true;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096)) return true;
        InvalidateRect(window, nullptr, FALSE);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    auto steam = std::make_unique<LibraryMessage>(); steam->account = 1;
    Game recent{8800, L"Steam fixture"}; recent.last_played = 100; steam->games.push_back(recent);
    app.onLibrary(std::move(steam));
    const auto find = [&](settings_ui::Id id, GameSource source = GameSource::steam) {
        return std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& row) {
            return row.id == id && (id != settings_ui::Id::pc_platform || row.source == source);
        });
    };
    const auto select = [&](auto row) {
        app.settings_state_.options = true;
        app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(row - app.settings_rows_.begin());
    };
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library));
    app.platforms_all_ = true; app.buildSettingsRows(); // The stores that are off: "Więcej platform" open.

    // EA: Połącz opens ea.com's sign-in, then the silent token page, and focuses the paste field.
    auto ea_row = find(settings_ui::Id::pc_platform, GameSource::ea);
    if (ea_row == app.settings_rows_.end() || ea_row->value != L"Opcje") return 1901;
    select(ea_row); app.settings_state_.editing = true;
    app.settingsActivate();
    if (app.settings_state_.platform() != GameSource::ea || app.settings_rows_[0].id != settings_ui::Id::pc_connect) return 1916;
    const auto opened_before = dispatched.size();
    app.settingsActivate(); // Connect within EA, not from the store overview.
    if (dispatched.size() != opened_before + 2 || dispatched[dispatched.size() - 2] != ea::login_url || dispatched.back() != ea::token_url ||
        !app.ea_import_.awaiting || !app.editingSecret() ||
        app.settings_rows_[app.settings_state_.row()].id != settings_ui::Id::ea_callback) return 1902;
    if (!capture(L"ea-import-paste.png")) return 1903;
    // The worker's result: a saved list with one owned game.
    Game owned; owned.source = GameSource::ea; owned.kind = GameKind::store; owned.installed = false;
    owned.source_id = "1026480"; owned.name = L"Dead Space"; owned.account_id = "1000123456789";
    web_import::Snapshot snapshot{"1000123456789", 1790000000, {owned}};
    app.cancelWebImport(GameSource::ea);
    app.ea_import_.busy = true; app.ea_import_.generation = 7;
    auto stale = std::make_unique<StoreImportMessage>(); stale->source = GameSource::ea; stale->generation = 6; stale->snapshot = snapshot;
    app.onStoreImport(std::move(stale));
    if (!app.ea_import_.busy || app.ea_import_.snapshot) return 1904; // An older import cannot land.
    auto done = std::make_unique<StoreImportMessage>(); done->source = GameSource::ea; done->generation = 7; done->snapshot = snapshot;
    app.onStoreImport(std::move(done));
    if (app.ea_import_.busy || !app.ea_import_.snapshot || !app.settings_.enabled_pc_sources.contains("ea")) return 1905;
    // The scan merges the saved list (as refreshPcLibraries' worker does).
    auto pc = std::make_unique<PcLibraryMessage>(); pc->generation = app.pc_token_->load();
    pc->library = mergeImportedLibrary({}, snapshot.games); pc->ea_import = snapshot;
    app.onPcLibrary(std::move(pc));
    app.buildSettingsRows();
    ea_row = find(settings_ui::Id::pc_connect, GameSource::ea);
    if (ea_row == app.settings_rows_.end() || ea_row->value != L"Zmień konto" || ea_row->description != L"Biblioteka: 1 · Zainstalowane: 0" ||
        find(settings_ui::Id::ea_refresh) == app.settings_rows_.end() || find(settings_ui::Id::ea_remove) == app.settings_rows_.end()) return 1906;
    if (!capture(L"ea-import-settings.png")) return 1907;
    app.openPcLibrary(GameSource::ea);
    if (app.cards_.size() != 1 || app.actionLabel(app.cards_[0].game) != L"Instaluj") return 1908;
    app.openDetails(app.cards_[0].game);
    auto count = dispatched.size();
    app.launch(); app.finishLaunch();
    if (dispatched.size() != count + 1 || dispatched.back() != L"origin2://game/launch?offerIds=1026480&autoDownload=1" || !app.game_sessions_.empty()) return 1909;

    // Battle.net: Importuj opens the sign-in and the game list pages, then the paste field.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library)); app.buildSettingsRows();
    app.openPlatformSettings(GameSource::battlenet);
    const auto opt_in = find(settings_ui::Id::openbnet_toggle);
    if (app.settings_.openbnet_enabled || opt_in == app.settings_rows_.end() ||
        find(settings_ui::Id::openbnet_more) == app.settings_rows_.end() ||
        find(settings_ui::Id::openbnet_source) != app.settings_rows_.end()) return 1921;
    select(opt_in);
    count = dispatched.size();
    app.settingsActivate();
    if (!app.settings_.openbnet_enabled || !app.settings_.enabled_pc_sources.contains("battlenet") || dispatched.size() != count ||
        !capture(L"openbnet-settings-tv.png")) return 1922;
    app.desktop_mode_ = true;
    if (!capture(L"openbnet-settings-desktop.png")) return 1923;
    app.desktop_mode_ = false;
#ifdef _WIN32
    constexpr bool signs_in = true;
#else
    constexpr bool signs_in = false; // OpenBNet has no sign-in window there: the games come from the pasted page.
#endif
    if ((find(settings_ui::Id::pc_connect) == app.settings_rows_.end()) == signs_in ||
        (find(settings_ui::Id::battlenet_import) != app.settings_rows_.end()) == signs_in ||
        find(settings_ui::Id::openbnet_folder) != app.settings_rows_.end()) return 1926;
    // The standalone case uses the real WebView2 control with every URL intercepted by testPage.
    const auto finish = [&] {
        const auto until = GetTickCount64() + 30000;
        while (app.battlenet_import_.busy && GetTickCount64() < until) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.hwnd == window && msg.message == store_import_message)
                    app.onStoreImport(std::unique_ptr<StoreImportMessage>(reinterpret_cast<StoreImportMessage*>(msg.lParam)));
                else { TranslateMessage(&msg); DispatchMessageW(&msg); }
            }
            Sleep(10);
        }
        return !app.battlenet_import_.busy;
    };
    if (exercise_browser && BrowserWindow::runtimeAvailable()) {
        app.browser_ = std::make_unique<BrowserWindow>();
        app.browser_->testPage(LR"html(<!doctype html><script>
            window.fetch=async path=>({ok:true,json:async()=>({gameAccounts:[{titleId:4613486}],battleTag:'Demo#0000'})});
            if(location.pathname!='/overview') location.replace('/overview');
            </script>)html");
        select(find(settings_ui::Id::pc_connect)); app.settingsActivate();
        if (!finish() || !app.battlenet_import_.snapshot || app.battlenet_import_.snapshot->games.size()!=1 ||
            !web_import::load(userConfigDirectory(), GameSource::battlenet)) return 1929;
        select(find(settings_ui::Id::pc_connect)); app.settingsActivate();
        if (!finish() || app.battlenet_import_.snapshot->account != "openbnet:Demo#0000") return 1930;
    } else {
        auto synced = std::make_unique<StoreImportMessage>();
        synced->source = GameSource::battlenet;
        synced->generation = app.battlenet_import_.generation;
        synced->snapshot.account = "openbnet:Demo#0000";
        synced->snapshot.synced_at = 1760001000;
        Game blizzard; blizzard.name = L"Diablo IV"; blizzard.kind = GameKind::store; blizzard.source = GameSource::battlenet;
        blizzard.source_id = "Fen"; blizzard.account_id = synced->snapshot.account;
        synced->snapshot.games.push_back(blizzard);
        app.onStoreImport(std::move(synced));
    }
    Game wow;
    wow.source = GameSource::battlenet; wow.kind = GameKind::store;
    wow.source_id = "WoWF"; wow.name = L"WoW: Forever"; wow.installed = false;
    wow.account_id = "demo"; wow.openbnet_managed = true;
    if (!app.actionEnabled(wow) || app.actionLabel(wow) != L"Zainstaluj") return 1932;
    app.launchGame(wow);
    auto& install = app.gog_install_ui_;
    if (!install.open || install.request.install_directory.filename() != L"OpenBNet-wowf" ||
        install.row != 3 || !capture(L"openbnet-install-tv.png")) return 1933;
    app.desktop_mode_ = true;
    if (!capture(L"openbnet-install-desktop.png")) return 1934;
    auto progress = install.snapshot;
    progress.state = gog::InstallState::downloading; progress.done = 980ull << 20; progress.total = 1000ull << 20;
    app.bnetInstallProgress(progress);
    if (install.snapshot.playable || app.actionLabel(install.game) == L"Graj") return 1935;
    progress.playable = true;
    app.bnetInstallProgress(progress);
    std::vector<downloads_ui::Row> rows;
    auto games = app.collectDownloads(rows);
    if (games.empty() || !games[0].installation.playable || rows[0].status.find(L"Gotowa do gry") == std::wstring::npos ||
        app.actionLabel(games[0]) != L"Graj" || !capture(L"openbnet-install-ready.png")) return 1936;
    app.desktop_mode_ = false;
    install.row = 0;
    if (!capture(L"openbnet-install-ready-tv.png")) return 1939;
    // The test build can omit the packaged helper. No external process runs.
    install.game.play_action = {L"test-openbnet.exe", L"--play wowf", {}, ActionKind::play};
    app.settings_.launch_animation = false;
    app.gogInstallAccept();
    if (install.open || !app.pending_launch_ || primaryGameAction(app.pending_game_).target != L"test-openbnet.exe") return 1940;
    app.pending_launch_ = false;
    app.pending_game_ = {};
    install.open = true;
    progress.waiting_for_game = true;
    app.bnetInstallProgress(progress);
    if (gog_install_ui::openBnetStatus(install).find(L"Zamknij") == std::wstring::npos) return 1937;
    if (!capture(L"openbnet-install-waiting.png")) return 1941;
    app.gogInstallKey(VK_ESCAPE, false);
    install = {}; app.desktop_mode_ = false;
    if (dispatched.size() != count) return 1938;
    auto linked = find(settings_ui::Id::pc_connect);
#ifdef __APPLE__ // No sign-in window of OpenBNet's there, so no account row.
    const bool account_shown = linked == app.settings_rows_.end();
#else
    const bool account_shown = linked != app.settings_rows_.end() && linked->title == L"Demo#0000";
#endif
    if (!account_shown ||
        find(settings_ui::Id::openbnet_library) == app.settings_rows_.end() || !capture(L"openbnet-linked.png")) return 1927;
    select(find(settings_ui::Id::openbnet_more));
    app.settingsActivate();
    if (find(settings_ui::Id::openbnet_source) == app.settings_rows_.end() ||
        find(settings_ui::Id::battlenet_remove) == app.settings_rows_.end() || !capture(L"openbnet-options.png")) return 1928;
    if (exercise_browser && BrowserWindow::runtimeAvailable()) {
        select(find(settings_ui::Id::battlenet_remove)); app.settingsActivate(); app.settingsActivate();
        if (!finish() || app.battlenet_import_.snapshot || web_import::load(userConfigDirectory(), GameSource::battlenet)) return 1931;
    } else app.battlenet_import_.snapshot.reset();
    select(find(settings_ui::Id::openbnet_source));
    app.settingsActivate();
    if (dispatched.size() != count + 1 || dispatched.back() != L"https://github.com/GloriousEggroll/openbnet") return 1924;
    select(find(settings_ui::Id::openbnet_toggle));
    app.settingsActivate();
    if (app.settings_.openbnet_enabled || find(settings_ui::Id::openbnet_folder) != app.settings_rows_.end() ||
        find(settings_ui::Id::openbnet_client) != app.settings_rows_.end()) return 1925;
    auto import_row = find(settings_ui::Id::battlenet_import);
    if (import_row == app.settings_rows_.end() || import_row->value != L"Importuj") return 1910;
    select(import_row);
    count = dispatched.size();
    app.settingsActivate();
    if (dispatched.size() != count + 2 || dispatched.back() != L"https://account.battle.net/api/games-and-subs" || !app.battlenet_import_.awaiting ||
        !app.editingSecret() || app.settings_rows_[app.settings_state_.row()].id != settings_ui::Id::battlenet_callback) return 1911;
    if (!capture(L"battlenet-import-paste.png")) return 1912;
    app.cancelWebImport(GameSource::battlenet);
    if (app.battlenet_import_.awaiting || find(settings_ui::Id::battlenet_callback) != app.settings_rows_.end()) return 1913;
    // A pasted page that is not the list is reported, nothing is saved.
    app.battlenet_import_.busy = true; app.battlenet_import_.generation = 3;
    auto invalid = std::make_unique<StoreImportMessage>(); invalid->source = GameSource::battlenet; invalid->generation = 3; invalid->invalid = true;
    app.onStoreImport(std::move(invalid));
    if (app.battlenet_import_.busy || app.battlenet_import_.snapshot || app.notifications_.empty()) return 1914;
    // Removing the EA list asks the worker; its result clears the saved state.
    app.ea_import_.busy = true; app.ea_import_.generation = 8;
    auto cleared = std::make_unique<StoreImportMessage>(); cleared->source = GameSource::ea; cleared->generation = 8; cleared->cleared = true;
    app.onStoreImport(std::move(cleared));
    app.openPlatformSettings(GameSource::ea); app.buildSettingsRows();
    if (app.ea_import_.snapshot || find(settings_ui::Id::ea_remove) != app.settings_rows_.end()) return 1915;
    return 0;
}
