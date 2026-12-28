// Included after LauncherUiTest. Zapisy, one PC game through a stand-in for Ludusavi (a script with its answers; not
// on Windows): the first backup waits for the player's yes, the folder of the backups is named to it, the game's own
// switch, and folders of saves which take the data set's place.
int LauncherUiTest::saves(HWND window) {
#ifdef _WIN32
    (void)window;
    return 0;
#else
    using settings_ui::Id;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    if (!app.renderer_.initialize(window)) return 32000;
    const auto root = userConfigDirectory();
    const auto tool = root / "tools/ludusavi", folder = root / "copies", own = root / "my saves";
    std::error_code ec;
    for (const auto& path : {tool, folder, own}) std::filesystem::create_directories(path, ec);
    for (const auto* file : {"ludusavi-titles.tsv", "save-folders.tsv"}) std::filesystem::remove(root / file, ec);
    for (const auto* file : {"done", "calls"}) std::filesystem::remove(tool / file, ec);
    const auto write = [](const std::filesystem::path& file, const std::string& text) { std::ofstream(file, std::ios::binary) << text; };
    write(tool / "ludusavi.portable", "");
    write(tool / "config.yaml", "backup:\n  path: \"" + folder.string() + "\"\nrestore:\n  path: /elsewhere\ncustomGames: []\n");
    // Its own answers (0.31.0), shortened. Listing the backups without --path looks into restore.path: none there.
    write(tool / "ludusavi", R"sh(#!/bin/sh
cd "${0%/*}"
echo "$*" >> calls
case "$*" in
"find --api --steam-id 413150") echo '{"games":{"Stardew Valley":{"score":1.0}}}';;
find*"-- "*) all="$*"; name="${all##*-- }"; known=; while IFS= read -r line; do case "$line" in *"name: \"$name\""*) known=1;; esac; done < config.yaml
  if [ "$known" ]; then echo "{\"games\":{\"$name\":{\"score\":1.0}}}"; else echo '{"errors":{"unknownGames":["x"]},"games":{}}'; fi;;
"find"*) echo '{"games":{}}';;
"backup "*) case "$*" in *--preview*) ;; *) echo made > done;; esac
  echo '{"overall":{"processedGames":1,"processedBytes":52480},"games":{"Stardew Valley":{"files":{"/home/me/.config/StardewValley/Saves/Farm_1/Farm_1":{"change":"New","bytes":51200},"/home/me/.config/StardewValley/Saves/Farm_1/SaveGameInfo":{"change":"New","bytes":1280}}}}}';;
"backups "*) case "$*" in *--path*) test -f done && echo '{"games":{"Stardew Valley":{"backupPath":"/b/Stardew Valley","backups":[{"name":"backup-20261223T165808Z","when":"2026-12-23T16:58:08Z","locked":false}]}}}' && exit 0;; esac; echo '{"games":{}}';;
esac
)sh");
    std::filesystem::permissions(tool / "ludusavi", std::filesystem::perms::owner_all, ec);

    const auto waitUntil = [&](auto&& predicate) {
        for (const auto end = GetTickCount64() + 5000; GetTickCount64() < end; Sleep(5)) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.hwnd == window && msg.message == remote_message) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(msg.lParam)));
                else { TranslateMessage(&msg); DispatchMessageW(&msg); }
            }
            if (predicate()) return true;
        }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t shots[4096]{};
        if (!GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", shots, 4096)) return true;
        for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(40); app.tick(); }
        return app.renderer_.captureForTest(std::filesystem::path(shots) / name, [&] { app.paint(); });
    };
    const auto calls = [&](const std::string& text) { return file_io::readText(tool / "calls", 1 << 20).find(text) != std::string::npos; };

    Game farm{413150, L"Stardew Valley"}; farm.installed = true; farm.last_played = 5000;
    Game other{367520, L"Hollow Knight"}; other.installed = true; other.last_played = 4000;
    auto library = std::make_unique<LibraryMessage>(); library->account = 1; library->games = {farm, other};
    app.onLibrary(std::move(library));
    const auto key = gameKey(farm);
    const auto row = [&](Id id) -> const settings_ui::Row* {
        const auto found = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const auto& item) { return item.id == id; });
        return found == app.settings_rows_.end() ? nullptr : &*found;
    };

    const auto accept = [&](Id id) { const auto* found = row(id); if (found) app.saveCenterActivate(settings_ui::Row(*found)); }; // A copy: the rows are made again.

    // After a game nothing is copied yet: a notice, once.
    app.gameSaves(farm, false, true); app.gameSaves(farm, false, true);
    if (calls("backup") || app.notifications_.size() != 1) return 32001;
    // A backup asked for: its page with what Ludusavi took the game for.
    app.gameSaves(farm, false, false);
    if (!app.settingsOpen() || !app.settings_state_.at(settings_ui::Page::save_game) || !row(Id::save_info)) return 32002;
    if (!waitUntil([&] { return app.saves_.check.done && app.saves_.loaded; }) || !row(Id::save_confirm)) {
        std::cerr << "check done " << app.saves_.check.done << ", title " << app.saves_.check.title.size() << ", lists " << app.saves_.loaded
                  << ", calls:\n" << file_io::readText(tool / "calls", 1 << 20);
        return 32003;
    }
    if (row(Id::save_backup_now) || app.settings_rows_[static_cast<size_t>(app.settings_state_.row())].id != Id::save_confirm) return 32022; // Only the question, in focus.
    if (row(Id::save_confirm)->title != L"Stardew Valley" || row(Id::save_confirm)->description.find(L"SaveGameInfo") == std::wstring::npos || calls("backup --api")) return 32004;
    if (!capture(L"saves-confirm-tv.png")) return 32005;
    // Yes: the backup, and the page lists it although Ludusavi restores from another folder.
    accept(Id::save_confirm);
    if (!waitUntil([&] { return row(Id::save_restore_entry) != nullptr; })) {
        std::cerr << "backups listed " << app.saves_.ludusavi.size() << ", busy " << app.saves_.busy.size() << ", calls:\n" << file_io::readText(tool / "calls", 1 << 20);
        return 32006;
    }
    if (row(Id::save_confirm) || !calls("backups --api --path " + folder.string()) || app.saveStatus(farm).ludusavi != 1) return 32007;
    if (!capture(L"saves-game-tv.png")) return 32008;
    // Its own switch: on for this game only, then as everywhere again.
    if (app.saveAutomatic(farm, app.settings_.save_backup_after_game)) return 32009;
    accept(Id::save_auto_game);
    if (!app.saveAutomatic(farm, false) || app.saveAutomatic(other, false) || !row(Id::save_auto_game)->checked) return 32010;
    accept(Id::save_auto_game);
    if (!app.settings_.save_backup_games.empty()) return 32011;
    // A folder of its own: an own game in Ludusavi's settings under the same title; taken away again.
    accept(Id::save_folder_add);
    app.fileBrowserPick(own);
    if (!waitUntil([&] { return !ludusavi::customTitles(file_io::readText(tool / "config.yaml", 1 << 20)).empty(); })) {
        std::cerr << "folders " << (app.saveFolders(key) ? app.saveFolders(key)->size() : 0) << ", notice " << (app.notifications_.empty() ? std::string{} : text_encoding::utf8Lenient(app.notifications_.back().subtitle))
                  << '\n' << file_io::readText(tool / "calls", 1 << 20) << file_io::readText(tool / "config.yaml", 1 << 20);
        return 32012;
    }
    if (ludusavi::customTitles(file_io::readText(tool / "config.yaml", 1 << 20)) != std::vector<std::wstring>{L"Stardew Valley"} || !std::filesystem::exists(tool / "config.yaml.launchme")) return 32013;
    if (!waitUntil([&] { return row(Id::save_folder_remove) != nullptr; }) || !capture(L"saves-folders-tv.png")) return 32014;
    {   // Kept between runs.
        Launcher next; next.loadLudusaviTitles();
        if (!next.saveFolders(key) || next.saveFolders(key)->front() != own || next.ludusavi_titles_[key] != L"Stardew Valley") return 32015;
    }
    accept(Id::save_folder_remove); accept(Id::save_folder_remove); // Asked, then confirmed.
    if (!waitUntil([&] { return ludusavi::customTitles(file_io::readText(tool / "config.yaml", 1 << 20)).empty(); }) || app.saveFolders(key)) return 32016;
    // A game it does not know: said so, with the folder as the way out.
    app.gameSaves(other, false, false);
    if (!waitUntil([&] { return app.saves_.check.done && app.saves_.check.key == gameKey(other); }) || !app.saves_.check.title.empty() || row(Id::save_confirm) || !row(Id::save_folder_add)) return 32017;
    if (!capture(L"saves-unknown-tv.png")) return 32018;
    while (app.settingsOpen()) app.back();
    // The window: the switch in the game's column.
    app.setDesktopMode(true);
    for (size_t i = 0; i < app.cards_.size(); ++i) if (gameKey(app.cards_[i].game) == key) app.focusCard(i);
    if (!capture(L"saves-desktop.png")) return 32019;
    const auto chip = app.renderer_.desktopAutoBackup();
    if (chip.bottom <= chip.top) return 32020;
    app.click((chip.left + chip.right) / 2, (chip.top + chip.bottom) / 2, false); app.desktopPointerUp((chip.left + chip.right) / 2, (chip.top + chip.bottom) / 2); app.pointerUp();
    if (!app.saveAutomatic(farm, false) || !capture(L"saves-desktop-on.png")) return 32021;
    app.settings_.save_backup_games.clear();
    app.setDesktopMode(false);

    // A Switch 2 game in Lichii, which the player set up by hand as that system's emulator: its saves beside the program.
    const auto lichii = root / "emu" / "lichii" / "lichii.exe", rom = root / "roms" / "switch2" / "Mario Kart World [0400C3F00006E000].nsp";
    const auto saved = lichii.parent_path() / "nand" / "user" / "save" / "0000000000000000" / "A8F316A488F705DEA7045D3DCE943AA9" / "0400C3F00006E000";
    for (const auto& path : {rom.parent_path(), saved}) std::filesystem::create_directories(path, ec);
    write(lichii, "x"); write(rom, "x"); write(saved / "save.dat", "laps");
    auto setup = std::make_shared<emulation_scan::Setup>();
    setup->rules.push_back({L"switch2", L"Switch 2", L".nsp|.xci", {}, rom.parent_path(), {L"switch2"}, true});
    setup->choices.systems["switch2"] = "switch2";
    setup->detected.push_back({L"switch2", emulators::Via::manual, lichii, {}, {}, {}});
    app.emulation_setup_ = setup;
    Game kart; kart.name = L"Mario Kart World"; kart.kind = GameKind::nonsteam; kart.platform = L"Switch 2"; kart.rom = rom; kart.installed = true;
    app.rom_library_ = {kart};
    const auto query = app.saveQuery(kart);
    if (!query || query->emulator != L"switch2" || query->program != lichii) return 32030;
    const auto kart_key = gameKey(kart);
    app.openSaveCenter(&kart);
    if (!waitUntil([&] { return app.saves_.located_key == kart_key && app.saves_.located_done; }) || !app.saves_.located.known || app.saves_.located.items.size() != 1) return 32031;
    app.gameSaves(kart, false, false);
    if (!waitUntil([&] { return app.saves_.games.contains(kart_key) && !app.saves_.games[kart_key].empty(); })) {
        std::cerr << (app.notifications_.empty() ? std::string{} : text_encoding::utf8Lenient(app.notifications_.back().subtitle)) << '\n';
        return 32032;
    }
    app.notifications_.clear();
    if (!waitUntil([&] { return !app.saves_.busy.contains(kart_key) && !app.saves_.loading && row(Id::save_backup_now) && !row(Id::save_backup_now)->locked; }) ||
        row(Id::save_backup_now)->description.find(L"Lichii") == std::wstring::npos || !capture(L"saves-switch2-tv.png")) return 32033;
    // Damaged, then put back.
    write(saved / "save.dat", "gone");
    app.gameSaves(kart, true, false, app.saves_.games[kart_key].front().name);
    if (!waitUntil([&] { return file_io::readText(saved / "save.dat", 64) == "laps"; })) return 32034;
    if (!waitUntil([&] { return !app.saves_.busy.contains(kart_key); })) return 32035;
    while (app.settingsOpen()) app.back();
    // The emulator is in the list with its data folder, though it was set up by hand.
    app.saveCenterLoad(true);
    if (!waitUntil([&] { return std::any_of(app.saves_.found.begin(), app.saves_.found.end(), [](const auto& emulator) { return emulator.id == L"switch2" && emulator.name == L"Lichii" && !emulator.folders.empty(); }); })) return 32036;
    return 0;
#endif
}
