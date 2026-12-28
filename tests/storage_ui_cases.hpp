#pragma once

// System and storage → Drives and game sizes: games only (a store's client is a program with every game of the store
// in its folder), and the ways to remove one, in the window and in TV mode.
int LauncherUiTest::storagePages(HWND window) {
    using settings_ui::Category;
    using settings_ui::Page;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 33700;
    app.overlay_backend_.foreground = [window] { return window; };
    wchar_t folder[4096]{};
    const DWORD count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
    const auto capture = [&](const wchar_t* name) {
        for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); }
        app.paint();
        return !count || count >= 4096 || app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };

    // A store's client in a folder with its games, an ordinary program, the Stores' own tile, and three games.
    const auto root = userConfigDirectory() / L"storage-fixture";
    const auto client = root / L"Client";
    std::filesystem::create_directories(client / L"steamapps" / L"common");
    std::ofstream(client / L"client.exe", std::ios::binary) << "MZ";
    std::ofstream(client / L"steamapps" / L"common" / L"game.bin", std::ios::binary) << std::string(200000, 'x');
    Game program;
    program.kind = GameKind::store; program.source = GameSource::app; program.source_id = "steam"; program.name = L"Steam"; program.installed = true;
    program.play_action = GameAction{(client / L"client.exe").wstring(), {}, client, ActionKind::open_client};
    Game tile = program; tile.source = GameSource::custom; tile.source_id = "launcher:steam";
    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    const wchar_t* names[] = {L"Alan Wake", L"Celeste", L"Hades"};
    for (uint32_t i = 0; i < 3; ++i) {
        Game game{9700 + i, names[i]};
        game.installed = true; game.size_bytes = (30ull - 9 * i) << 30;
        library->games.push_back(std::move(game));
    }
    app.onLibrary(std::move(library));
    app.public_library_.push_back(program); app.public_library_.push_back(tile);
    if (app.gameSizeBytes(program) || app.gameSizeBytes(tile) || !app.gameSizeBytes(app.public_library_[0])) return 33701;
    app.storageMeasure(true);
    MSG message{};
    for (int i = 0; i < 400 && !app.storage_.measured; ++i) {
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE)) {
            if (message.message == remote_message) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            else DispatchMessageW(&message);
        }
        Sleep(10);
    }
    if (!app.storage_.measured) return 33702;
    if (app.storage_.games.size() != 3 || app.storage_.total_games_bytes != (63ull << 30) ||
        std::any_of(app.storage_.games.begin(), app.storage_.games.end(), [](const auto& one) { return one.name == L"Steam"; })) return 33703;

    for (const bool desktop : {true, false}) {
        app.setDesktopMode(desktop);
        app.openSettings();
        app.settings_state_.selectCategory(static_cast<int>(Category::system)); app.buildSettingsRows();
        app.openSettingsPage(Page::storage);
        if (!capture(desktop ? L"storage-desktop.png" : L"storage-tv.png")) return 33704;
        app.openSettingsPage(Page::storage_games);
        app.settings_state_.options = true;
        std::vector<int> bins;
        for (size_t i = 0; i < app.settings_rows_.size(); ++i) if (app.settings_rows_[i].badge_danger) bins.push_back(static_cast<int>(i));
        if (bins.size() != 3) return 33705;
        if (!capture(desktop ? L"storage-games-desktop.png" : L"storage-games-tv.png")) return 33706;
        // The first press asks; the second would remove.
        app.settings_state_.selected[app.settings_state_.category] = bins[1]; app.settings_state_.subcontrol = 0;
        app.storage_.confirm_delete_key = app.settings_rows_[static_cast<size_t>(bins[1])].key; app.buildSettingsRows();
        if (!capture(desktop ? L"storage-confirm-desktop.png" : L"storage-confirm-tv.png")) return 33707;
        app.storage_.confirm_delete_key.clear();
        app.closeSettingsPage(); app.closeSettingsPage();
    }
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    return 0;
}
