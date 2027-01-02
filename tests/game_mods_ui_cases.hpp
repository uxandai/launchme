// Included after LauncherUiTest: Opcje uruchamiania → Mody. A Windows game with a folder gets a third tab:
// its program's folder, then a row per mod with its method and install / update / remove; an emulated game's
// mods go into its emulator's folder (ReShade alone). What is installed shows as badges on the game's page
// and in the desktop window's pane; Ustawienia → Uruchamianie → Mody gier holds the preferred methods.
// The network and the shell are injected (game_mods::Services): nothing is downloaded or started.
// Captures: game-mods-*.png.
#include "../src/library/emulation_scan.hpp"
#include "../src/library/game_mods_sources.hpp"
#include "../src/platform/file_io.hpp"
#include "../src/platform/zip_archive.hpp"

int LauncherUiTest::gameMods(HWND window) {
#ifndef _WIN32
    (void)window;
    return 0; // Mods are put beside a Windows program by Launchme for Windows only (Launcher::modTarget).
#endif
    using custom_game_ui::Item;
    namespace ui = custom_game_ui;
    namespace fs = std::filesystem;
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.boundary_feedback_ = [] {};
    app.steam_executable_ = [] { return std::filesystem::path(L"C:\\Steam\\steam.exe"); };
    if (!app.renderer_.initialize(window)) return 23000;
    const auto pump = [&] {
        MSG m{}; while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
            app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
    };
    const auto wait = [&](const auto& ready) {
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) { pump(); if (ready()) return true; Sleep(5); }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        if (!count || count >= 4096) { app.paint(); return true; }
        std::filesystem::create_directories(folder);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto write = [](const fs::path& file, std::string_view bytes) {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    };
    // A game's installation: Unreal's layout, its own DLSS; the "servers": ReShade's page, its setup (a zip
    // as the real one carries), the shaders.
    const auto root = userConfigDirectory() / L"mods-fixture";
    std::error_code ec;
    fs::remove_all(root, ec);
    const auto install = root / L"steamapps" / L"common" / L"Ćma Nocna";
    const auto binaries = install / L"CmaNocna" / L"Binaries" / L"Win64";
    write(binaries / L"CmaNocna-Win64-Shipping.exe", std::string(4096, 'x'));
    write(install / L"CmaNocna.exe", "launcher stub");
    write(install / L"Engine" / L"Plugins" / L"DLSS" / L"nvngx_dlss.dll", "dlss");
    const auto server = root / L"server";
    const auto zip = [&](const fs::path& file, const std::vector<std::pair<std::string, std::string>>& entries) {
        fs::create_directories(file.parent_path());
        zip_archive::Writer writer;
        if (!writer.open(file)) return false;
        for (const auto& [name, bytes] : entries) if (!writer.add(name, bytes)) return false;
        return writer.finish();
    };
    // A program with the archive appended, as ReShade's setup is.
    if (!zip(server / L"setup.zip", {{"ReShade64.dll", "reshade 64"}, {"ReShade32.dll", "reshade 32"}})) return 23001;
    {
        const auto archive = file_io::readText(server / L"setup.zip", 1024 * 1024);
        std::ofstream(server / L"setup.exe", std::ios::binary) << "MZ" << std::string(4096, '\x90') << archive;
    }
    if (!zip(server / L"slim.zip", {{"reshade-shaders-slim/Shaders/ReShade.fxh", "fxh"}})) return 23002;
    std::atomic_int fetches{0};
    app.mod_services_ = [&](std::shared_ptr<std::atomic_bool>) {
        game_mods::Services services;
        services.fetch = [&](const std::wstring& url) {
            ++fetches;
            HttpResponse response;
            if (url != game_mods::sources::reshade_page) { response.status = 404; return response; }
            const std::string page = R"(<a href="downloads/ReShade_Setup_6.8.0_Addon.exe">)";
            response.status = 200; response.body.assign(page.begin(), page.end());
            return response;
        };
        services.download = [&](const std::wstring& url, const fs::path& file) {
            const auto from = url == game_mods::sources::reshade_shaders ? server / L"slim.zip" :
                              url.ends_with(L"ReShade_Setup_6.8.0_Addon.exe") ? server / L"setup.exe" : fs::path{};
            if (from.empty()) return false;
            std::error_code copy;
            fs::create_directories(file.parent_path(), copy);
            fs::copy_file(from, file, fs::copy_options::overwrite_existing, copy);
            return !copy;
        };
        services.extract7z = [](const fs::path&, const fs::path&) { return false; };
        services.shell = [](std::wstring_view) { return launch_scripts::Result{}; };
        services.progress = [](std::wstring_view) {};
        services.cancelled = [] { return false; };
        return services;
    };
    app.mods_wait_ = true; // The install runs at once, on this thread.

    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    Game steam{23000, L"Ćma Nocna"}; steam.kind = GameKind::steam; steam.installed = true; steam.install_directory = install; steam.last_played = 100;
    library->games.push_back(steam);
    app.onLibrary(std::move(library));
    const auto settle = [&] { for (int i = 0; i < 40; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    app.settings_.home_layout = AppSettings::HomeLayout::shelves;
    app.showCategory(0); settle();
    const auto key = gameKey(steam);
    auto& editor = app.custom_editor_;
    using OptionKind = ui::Option::Kind;
    const auto location = [&](OptionKind kind) {
        const auto it = std::find_if(editor.options.begin(), editor.options.end(), [&](const auto& option) { return option.kind == kind; });
        return it == editor.options.end() ? fs::path{} : fs::path(it->value);
    };

    // Tryb TV: five tabs with Mody; going there scans the folder.
    app.openLaunchEditor(steam);
    if (!app.customEditorOpen() || !editor.mods_offered || !editor.music_offered || editor.tabCount() != 5) return 23003;
    app.customEditorTab(ui::Tab::mods);
    if (!editor.mods() || editor.focus != Item::tab_mods || editor.shows(ui::arguments_field) || editor.optionCount()) return 23004;
    const int offered = game_mods::offered(game_mods::Mod::dlss5) ? 6 : 4; // One column, every mod in it.
    if (!wait([&] { return app.mods_.scanned.contains(key) && !app.mods_.newest[0].empty(); })) return 23006;
    // Nothing of ours in the game: its groups, closed; its own DLSS is no mod in use.
    if (editor.modCount() != 2 || editor.mod_rows[0].group != ui::ModGroup::graphics || editor.mod_rows[1].group != ui::ModGroup::scaling || !editor.mod_rows[0].heading.empty()) return 23005;
    if (!capture(L"game-mods-closed.png")) return 23005;
    app.customEditorSpot(Item::mod_action, 0); app.customEditorAccept();
    if (editor.modCount() != 4 || editor.mod_row != 0 || editor.mod_rows[1].id != "mod:reshade") return 23005;
    app.customEditorSpot(Item::mod_action, 2); app.customEditorSpot(Item::mod_action, 0); app.customEditorAccept();
    if (editor.modCount() != 2 || editor.mod_row != 0) return 23005;
    const auto unfold = [&](ui::ModGroup group) { editor.openMods(group, true); app.modsPanelRefresh(false); };
    unfold(ui::ModGroup::graphics); unfold(ui::ModGroup::scaling);
    if (editor.modCount() != offered + 2) return 23005;
    if (editor.mod_folder != binaries.wstring()) return 23007; // The Shipping program's folder, not the installation's.
    if (location(OptionKind::folder) != install || location(OptionKind::game_file) != binaries / L"CmaNocna-Win64-Shipping.exe") return 23401;
    Game epic = steam;
    epic.kind = GameKind::store; epic.source = GameSource::epic; epic.source_id = "Fixture";
    epic.executable = install / L"CmaNocna.exe";
    const auto target = app.modTarget(epic);
    if (!target || !target->target.folder.empty() || target->target.root != install) return 23416;
    if (editor.mod_rows[1].detail.empty() || editor.mod_rows[3].group != ui::ModGroup::scaling || !editor.mod_rows[1].available) return 23301;
    app.customEditorSpot(Item::mod_action, 4);
    if (editor.mod_row != 4 || !capture(L"game-mods-upscalers.png")) return 23303;
    const auto rows = app.modsPanelMods();
    const auto row_of = [&](game_mods::Mod mod) {
        const auto id = static_cast<int>(std::find(rows.begin(), rows.end(), mod) - rows.begin());
        for (int i = 0; i < editor.modCount(); ++i) if (editor.mod_rows[i].install_index == id) return i;
        return -1;
    };
    if (row_of(game_mods::Mod::dlss) < 0) return 23304;
    if (!editor.mod_rows[static_cast<size_t>(row_of(game_mods::Mod::dlss))].available) return 23008; // Its own DLSS was found under the root.
    if (!editor.mod_rows[static_cast<size_t>(row_of(game_mods::Mod::dlss))].installed) return 23009; // Shown as what the game runs with.
    // Down enters the page: the folder's buttons, then ReShade's install; Left: its method.
    app.customEditorTab(ui::Tab::mods); app.customEditorFocus(Item::tab_mods);
    app.customEditorKey(VK_DOWN, false);
    if (editor.focus != Item::mods_folder && editor.focus != Item::mods_open) return 23010;
    app.customEditorFocus(Item::mods_folder);
    app.customEditorKey(VK_DOWN, false);
    if (editor.focus != Item::mod_action || editor.mod_row != 0) return 23011;
    app.customEditorKey(VK_DOWN, false);
    if (editor.mod_row != 1) return 23306;
    app.customEditorSpot(Item::mod_action, 1); app.customEditorKey(VK_LEFT, false);
    if (editor.focus != Item::mod_method) return 23012;
    app.customEditorTabStep(1);
    if (!editor.extras() || editor.subpage()) return 23013;
    app.customEditorTabStep(-1);
    if (!editor.mods() || editor.subpage() || editor.focus != Item::tab_mods) return 23013;
    if (!wait([&] { return app.mods_.scanned.contains(key); })) return 23307; // Back on the tab the folder is read again.
    app.customEditorSpot(Item::mod_action, 1); app.customEditorKey(VK_LEFT, false);
    if (editor.focus != Item::mod_method) return 23014;
    if (!capture(L"game-mods-tv.png")) return 23015;
    // A: the methods' list (DX11-12, OpenGL…); A picks one and goes on to the install; A again installs (the
    // injected servers), the row and the folder show it.
    app.customEditorAccept();
    if (!editor.dropdown.open || editor.dropdown.owner != Item::mod_method || editor.dropdown.items.size() < 2) return 23043;
    if (!capture(L"game-mods-tv-methods.png")) return 23044;
    app.customEditorKey(VK_RETURN, false);
    if (editor.dropdown.open || editor.focus != Item::mod_action || app.mods_.methods[0] != "dxgi.dll") return 23016;
    app.customEditorAccept();
    if (app.mods_.busy || editor.note_failed || editor.note.find(L"ReShade 6.8.0") == std::wstring::npos) { std::cerr << "note: " << text_encoding::utf8Lenient(editor.note) << '\n'; return 23017; }
    if (file_io::readText(binaries / L"dxgi.dll", 1024) != "reshade 64" || !file_io::isFile(binaries / L"ReShade.ini") ||
        !file_io::isFile(binaries / L"reshade-shaders" / L"Shaders" / L"ReShade.fxh")) return 23018;
    if (!wait([&] { return app.mods_.scanned.contains(key) && editor.mod_rows[0].removable; })) return 23019;
    if (editor.mod_rows[0].id != "mod:reshade" || editor.mod_rows[0].heading != tr(L"Aktywne") || editor.mod_rows[1].heading != tr(L"Dostępne") || editor.mod_row != 0) return 23045; // In use: on top.
    // The newest there is: nothing to press, and the focus is not left on "Usuń".
    if (!editor.mod_rows[0].current || !editor.mod_rows[0].action.empty() || editor.mod_rows[0].state.find(L"6.8.0") == std::wstring::npos || editor.focus != Item::mod_method) return 23020;
    if (!capture(L"game-mods-tv-installed.png")) return 23021;
    // The badges: the game's page in Tryb TV (a line under the facts), the desktop window's pane.
    app.closeCustomEditor();
    app.setLaunchFlags(key, launch_flag::hdr); // Opcje uruchamiania's HDR: a badge beside the mods'.
    const auto badges = app.modBadges(steam);
    if (std::find(badges.begin(), badges.end(), L"ReShade") == badges.end() || badges.back() != L"HDR") return 23023;
    app.showCategory(0); settle();
    const auto card = std::find_if(app.cards_.begin(), app.cards_.end(), [&](const auto& c) { return gameKey(c.game) == key; });
    if (card == app.cards_.end()) return 23036;
    app.openDetails(card->game); settle();
    if (app.screen_ != ScreenMode::details) return 23037;
    if (!capture(L"game-mods-details-tv.png")) return 23024;
    app.desktop_mode_ = true;
    const bool desktop_details = capture(L"game-mods-details-desktop.png");
    app.desktop_mode_ = false;
    if (!desktop_details) return 23038;
    app.settings_.mod_badges = false;
    if (!app.modBadges(steam).empty()) return 23025; // Off in Ustawienia → Uruchamianie.
    app.settings_.mod_badges = true;
    app.back();
    // "Usuń": asked twice, then the game's files are as before.
    app.openLaunchEditor(steam);
    app.customEditorTab(ui::Tab::mods);
    if (!wait([&] { return app.mods_.scanned.contains(key) && editor.mod_rows[0].removable; })) return 23026;
    app.desktop_mode_ = true; editor.desktop = true;
    const bool desktop_shot = capture(L"game-mods-desktop.png");
    app.desktop_mode_ = false; editor.desktop = false;
    if (!desktop_shot) return 23022;
    app.customEditorSpot(Item::mod_method, 0);
    app.customEditorKey(VK_RIGHT, false); // "Usuń" stands after the method.
    if (editor.focus != Item::mod_remove) return 23027;
    app.customEditorAccept();
    if (!editor.mod_rows[0].confirm_remove || !fs::exists(binaries / L"dxgi.dll")) return 23028; // Not yet.
    app.customEditorAccept();
    if (editor.note_failed || fs::exists(binaries / L"dxgi.dll") || fs::exists(binaries / L"reshade-shaders")) return 23029;
    if (!wait([&] { return app.mods_.scanned.contains(key) && !editor.mod_rows[0].installed; }) || editor.mod_rows[0].group != ui::ModGroup::graphics) return 23030;
    // "Zmień…": another folder is kept for the game (library state); the program's own drops it again.
    app.pick_path_ = [&](HWND, bool, const fs::path&) { return install; };
    app.customEditorFocus(Item::mods_folder);
    app.customEditorAccept();
    if (app.library_state_.mod_folders[key] != install.wstring()) return 23031;
    if (!wait([&] { return app.mods_.scanned.contains(key) && editor.mod_folder == install.wstring(); })) return 23032;
    app.closeCustomEditor();
    app.pick_path_ = {};

    // The desktop game menu: a group with one entry (Opcje gry: only Opcje uruchamiania…) is no submenu.
    app.desktop_mode_ = true;
    const auto at = std::find_if(app.cards_.begin(), app.cards_.end(), [&](const auto& c) { return gameKey(c.game) == key; });
    if (at == app.cards_.end()) return 23039;
    app.desktopFocus(static_cast<size_t>(at - app.cards_.begin()));
    app.desktopOpenGameMenu(300, 300, true);
    if (!app.desktop_menu_ || std::none_of(app.desktop_menu_->items.begin(), app.desktop_menu_->items.end(), [](const auto& item) {
            return item.action == desktop_ui::Action::launch_options && item.label == tr(L"Właściwości gry…"); })) return 23040;
    app.desktop_menu_.reset();
    app.desktop_mode_ = false;
    // A game found in a ROM folder (RPCS3's PS3_GAME): Właściwości gry → Uruchamianie with its switches and scripts.
    GameAction run; run.kind = ActionKind::play;
    const auto rom = emulation_scan::makeGame(L"Gra z PS3", L"PS3", root / L"roms" / L"BLES00001" / L"PS3_GAME" / L"USRDIR" / L"EBOOT.BIN", run);
    write(rom.rom, "fixture");
    if (!app.launchEditable(rom)) return 23041;
    app.openLaunchEditor(rom, ui::Tab::launch);
    if (!app.customEditorOpen() || editor.target != ui::Target::other || !editor.flags || editor.key != gameKey(rom) ||
        editor.managed.empty() || editor.focus != Item::option) return 23042;
    if (location(OptionKind::rom_file) != rom.rom || !location(OptionKind::game_file).empty() ||
        location(OptionKind::folder) != root / L"roms" / L"BLES00001") return 23402;
    const auto selectPath = [&](OptionKind kind) {
        app.customEditorTab(ui::pageOf(kind)); // Pliki i dodatki.
        for (int i = 0; i < static_cast<int>(editor.options.size()); ++i) if (editor.options[static_cast<size_t>(i)].kind == kind) {
            app.customEditorOption(i);
            return i;
        }
        return -1;
    };
    dispatched.clear();
    if (selectPath(OptionKind::folder) < 0) return 23403;
    app.customEditorKey(VK_RETURN, false);
    if (dispatched.size() != 1 || dispatched.back() != rom.install_directory.wstring() || editor.dirty) return 23404;
    if (selectPath(OptionKind::rom_file) < 0 || !capture(L"properties-rom-tv.png")) return 23405;
    app.customEditorKey(VK_RETURN, false);
    if (dispatched.size() != 2 || dispatched.back() != rom.rom.parent_path().wstring()) return 23406;
    app.closeCustomEditor();
    auto directory = rom;
    directory.rom = rom.install_directory;
    directory.install_directory = directory.rom.parent_path();
    app.openLaunchEditor(directory, ui::Tab::launch);
    if (location(OptionKind::folder) != directory.rom || !location(OptionKind::rom_file).empty()) return 23407;
    app.closeCustomEditor();

    Game bnet;
    bnet.source = GameSource::battlenet; bnet.source_id = "WoW"; bnet.name = L"World of Warcraft";
    bnet.kind = GameKind::store; bnet.openbnet_managed = true; bnet.installed = false;
    bnet.installation.phase = InstallPhase::downloading; bnet.installation.playable = true;
    bnet.play_action.edit().target = (root / "launchme-openbnet.exe").wstring();
    bnet.install_directory = root / "OpenBNet-wow";
    write(bnet.install_directory / ".launchme-owner", "wow");
    write(bnet.install_directory / ".launchme-executable", "_retail_/Wow.exe");
    const auto wow = bnet.install_directory / "_retail_" / "Wow.exe";
    write(wow, "fixture");
    app.openLaunchEditor(bnet, ui::Tab::launch);
    if (location(OptionKind::game_file) != wow || location(OptionKind::folder) != bnet.install_directory ||
        editor.managed != tr(L"Uruchamia OpenBNet.") || editor.pictureFrom() < 0 || !capture(L"properties-pc-launch-tv.png")) return 23408;
    if (selectPath(OptionKind::game_file) < 0 || !capture(L"properties-pc-tv.png")) return 23408;
    app.desktop_mode_ = editor.desktop = true;
    if (!capture(L"properties-pc-desktop.png")) return 23409;
    const auto& spots = app.renderer_.desktopModalHotspots();
    const desktop_ui::SheetHit wanted{desktop_ui::SheetHit::Kind::action, static_cast<int>(Item::option), selectPath(OptionKind::game_file)};
    const auto hit = std::find_if(spots.begin(), spots.end(), [&](const auto& spot) { return spot.hit == wanted; });
    if (hit == spots.end()) return 23410;
    const float scale = app.renderer_.desktopViewport().scale;
    app.desktopModalClick((hit->rect.right - 42) * scale, (hit->rect.top + hit->rect.bottom) * 0.5f * scale, false);
    if (dispatched.size() != 3 || dispatched.back() != wow.parent_path().wstring() || editor.dirty) return 23411;
    app.desktop_mode_ = editor.desktop = false;
    app.closeCustomEditor();
    bnet.installation = {};
    app.openLaunchEditor(bnet, ui::Tab::launch);
    if (!location(OptionKind::folder).empty() || !location(OptionKind::game_file).empty()) return 23412;
    app.closeCustomEditor();
    // An older installation without a binary hint. The editor is bigger than the game.
    bnet.source_id = "S2"; bnet.name = L"StarCraft II"; bnet.installed = true;
    bnet.install_directory = root / "OpenBNet-s2";
    const auto switcher = bnet.install_directory / "Support64" / "SC2Switcher_x64.exe";
    const auto runtime = bnet.install_directory / "Versions" / "Base98745" / "SC2_x64.exe";
    write(bnet.install_directory / ".launchme-owner", "s2");
    write(switcher, "MZ");
    write(bnet.install_directory / "Support64" / "SC2Editor_x64.exe", std::string(512, 'x'));
    write(runtime, std::string(128, 'x'));
    app.openLaunchEditor(bnet, ui::Tab::launch);
    if (location(OptionKind::game_file) != switcher || !wait([&] { return location(OptionKind::detected_file) == runtime; })) return 23413;
    if (selectPath(OptionKind::detected_file) < 0 || !capture(L"properties-sc2-tv.png")) return 23414;
    app.desktop_mode_ = editor.desktop = true;
    if (!capture(L"properties-sc2-desktop.png")) return 23415;
    app.desktop_mode_ = editor.desktop = false;
    app.closeCustomEditor();

    // Settings → Uruchamianie → Mody gier: the badges' switch, ReShade menu key, and a method per mod.
    const auto rows_settings = app.gameModsSettingsRows();
    if (rows_settings.size() != 7 || rows_settings[0].id != settings_ui::Id::mod_badges || rows_settings[1].key != "reshade" ||
        rows_settings[1].choices.size() != game_mods::methods(game_mods::Mod::reshade).size() ||
        rows_settings[2].id != settings_ui::Id::reshade_key) return 23033;
    app.settings_state_.choice = 2;
    app.gameModsSettingsChoose(rows_settings[1]);
    if (app.preferredModMethod(game_mods::Mod::reshade) != "d3d12.dll") return 23034;
    app.settings_state_.choice = 1; // Insert
    app.gameModsSettingsChoose(rows_settings[2]);
    if (app.settings_.reshade_key != "insert") return 23044;
    app.openLaunchEditor(Game{23001, L"Bez folderu"}); // Not installed: no Mody.
    if (editor.mods_offered) return 23035;
    app.closeCustomEditor();
    Game suggested = steam;
    suggested.name = L"Cyberpunk 2077";
    suggested.app_id = 1091500;
    const auto suggested_key = gameKey(suggested);
    app.openDetails(suggested);
    settle();
    app.requestModScan(suggested);
    if (!wait([&] { return !app.modTip(suggested).empty(); })) return 23307;
    settle();
    app.detailsMove(0, 1);
    if (app.detail_action_ != details_layout::mods_action) return 23316;
    app.detailsMove(1, 0);
    if (app.detail_action_ != details_layout::dismiss_mods_action) return 23317;
    app.detailsMove(-1, 0);
    app.detailsMove(0, -1);
    if (app.detail_action_ != 0) return 23318;
    settle();
    if (!app.detailsActions().mod_tip || !capture(L"mods-tip-tv.png")) return 23308;
    const auto play = app.detailsLayout().rect(app.detailsActions(), 0);
    if (app.details_glide_.valid && std::abs(app.details_glide_.box.top.value - play.top) > 1) return 23335;
    app.detailsMove(0, 1);
    settle();
    const auto banner = app.detailsLayout().modTip(false);
    if (!app.details_glide_.valid || std::abs(app.details_glide_.box.top.value - banner.top) > 1 ||
        !capture(L"mods-tip-tv-selected.png")) return 23336;
    app.desktop_mode_ = true;
    if (!capture(L"mods-tip-desktop.png")) return 23309;
    app.desktop_mode_ = false;
    app.detail_action_ = details_layout::mods_action;
    app.launch();
    if (!editor.mods() || !app.modTip(suggested).empty()) return 23310;
    // Recommendation links are drawn before the folder scan finishes. Actions require a completed scan.
    if (!wait([&] { return app.mods_.scanned.contains(suggested_key) && editor.modCount() > 1 &&
                           editor.mod_rows[1].url.starts_with(L"https://www.nexusmods.com/"); })) return 23311;
    if (!capture(L"mods-recommended-tv.png")) return 23312;
    app.desktop_mode_ = true;
    if (!capture(L"mods-recommended-desktop.png")) return 23313;
    std::wstring visited;
    app.browse_ = [&](const std::wstring& url) { visited = url; };
    editor.mod_row = 1;
    app.modsPanelAction(false);
    if (visited != editor.mod_rows[1].url) return 23319;
    // A new third-party file found after the scan triggers a fresh check before any download.
    write(binaries / "d3d12.dll", "external");
    unfold(ui::ModGroup::graphics);
    for (int i = 0; i < editor.modCount(); ++i) if (editor.mod_rows[static_cast<size_t>(i)].id == "mod:reshade") editor.mod_row = i;
    editor.focus = Item::mod_action;
    app.modsPanelAction(false);
    if (app.mods_.confirm_row != "mod:reshade" || !editor.note_failed || file_io::readText(binaries / "d3d12.dll", 100) != "external" ||
        !capture(L"mods-conflict-desktop.png")) return 23330;
    // Approving a collision must never silently approve newly discovered anti-cheat.
    write(binaries / "EasyAntiCheat" / "Settings.json", "{}");
    app.modsPanelAction(false);
    if (app.mods_.confirm_row != "mod:reshade" || editor.note.find(L"Easy Anti-Cheat") == std::wstring::npos ||
        file_io::readText(binaries / "d3d12.dll", 100) != "external") return 23337;
    app.modsPanelAction(false);
    if (app.mods_.confirm_row != "mod:reshade" || editor.note.find(L"d3d12.dll") == std::wstring::npos) return 23338;
    app.modsPanelChooseMethod(1);
    if (!app.mods_.confirm_row.empty()) return 23331;
    auto& emu = app.mods_.scanned.at(suggested_key);
    emu.emulator = app.mods_.emulator = true;
    emu.emulator_name = L"Dolphin";
    editor.managed = std::wstring(tr(L"Uruchamia emulator: ")) + emu.emulator_name + L".";
    emu.profile.serial = L"GMSE01";
    emu.profile.folder = root / "Dolphin" / "GameSettings";
    emu.profile.format = emulator_mods::Format::dolphin;
    editor.note.clear();
    emu.target.kind = game_mods::TargetKind::emulator;
    emu.recommendations = game_mods::recommend(emu.target, emu.profile.serial);
    emu.profile.options = {{L"60 FPS", "Gecko", true}, {L"16:9 Widescreen", "Gecko", false},
                           {L"Skip intro", "ActionReplay", true}, {L"Camera", "OnFrame", false},
                           {L"HUD", "Gecko", false}};
    editor.openMods(ui::ModGroup::emulator, true);
    editor.title = L"Super Mario Sunshine";
    app.modsPanelRefresh(false);
    editor.mod_row = 2;
    editor.focus = Item::mod_action;
    fs::path opened_mods;
    app.reveal_download_ = [&](const fs::path& path) { opened_mods = path; return true; };
    app.modsPanelFolder();
    if (opened_mods != emu.profile.folder || !fs::is_directory(opened_mods)) return 23339;
    if (editor.modCount() != 8 || !editor.mod_rows[2].installed || editor.mod_rows[3].installed || editor.mod_rows[6].name != L"HUD" || // All of them, in one column.
        !capture(L"mods-emulator-desktop.png")) return 23332;
    app.desktop_mode_ = false;
    if (!capture(L"mods-emulator-tv.png")) return 23340;
    app.desktop_mode_ = true;
    emu.profile.format = emulator_mods::Format::yuzu;
    emu.emulator_name = L"Eden";
    editor.managed = std::wstring(tr(L"Uruchamia emulator: ")) + emu.emulator_name + L".";
    emu.profile.serial = L"01006000040C2000";
    emu.profile.folder = root / "Eden" / "user" / "load" / emu.profile.serial;
    emu.recommendations.clear();
    emu.profile.options = {{L"1920x1080_widescreen_v101_", "ExeFS", true},
                           {L"3840x2160_widescreen_v101__db65b", "ExeFS", false}, {L"60fps_v101_", "ExeFS", true}};
    editor.title = L"Yoshi's Crafted World";
    app.modsPanelRefresh(false);
    editor.mod_row = 2;
    if (editor.mod_rows.at(2).profile_index != 1) return 23341;
    app.modsPanelAction(false);
    if (app.mods_.confirm_row != "profile:1" || editor.note.find(L"1920x1080") == std::wstring::npos ||
        !capture(L"mods-eden-conflict.png")) return 23342;
    emu.profile.format = emulator_mods::Format::cemu;
    emu.emulator_name = L"Cemu";
    editor.managed = std::wstring(tr(L"Uruchamia emulator: ")) + emu.emulator_name + L".";
    emu.profile.serial = L"00050000101C9500";
    emu.profile.folder = root / "Cemu" / "graphicPacks";
    emu.profile.options = {{L"FPS++", "Cemu", true, {}, true}};
    editor.title = L"The Legend of Zelda: Breath of the Wild";
    app.modsPanelRefresh(false);
    editor.mod_row = 1;
    app.modsPanelAction(false);
    if (app.mods_.confirm_row != "profile:0" || editor.note.find(L"Cemu") == std::wstring::npos ||
        !capture(L"mods-cemu-confirm.png")) return 23343;
    app.desktop_mode_ = false;
    app.closeCustomEditor();
    app.library_state_.dismissed_mod_tips.erase(suggested_key);
    app.detail_action_ = details_layout::dismiss_mods_action;
    app.launch();
    if (!app.modTip(suggested).empty() || app.customEditorOpen()) return 23314;
    app.library_state_.dismissed_mod_tips.erase(suggested_key);
    suggested.installed = false;
    if (!app.modTip(suggested).empty()) return 23315;
    fs::remove_all(root, ec);
    return 0;
}
