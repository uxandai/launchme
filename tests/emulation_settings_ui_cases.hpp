// Included after LauncherUiTest: Ustawienia → Biblioteka → Emulacja (src/app/emulation_settings.cpp)
// and Dodaj grę's "Wskaż folder" (src/app/add_game.cpp). The ROM scan reads a fixture computer only
// (emulation_environment_: EmuDeck's launchers and Emulators, a ROM folder, the registry off); the
// file dialogs are injected and nothing is started. Captures: emulation-*.png (Tryb TV and desktop).
int LauncherUiTest::emulationSettings(HWND window) {
    using namespace settings_ui;
    namespace ui = custom_game_ui;
    const auto root = userConfigDirectory() / L"emulation-fixture";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    const auto write = [](const std::filesystem::path& file, const std::string& text) {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    };
    // The fixture computer: PCSX2 behind EmuDeck's launcher, RetroArch without the SNES core, Vita3K.
    const auto pcsx2 = root / L"Programs" / L"PCSX2" / L"pcsx2-qtx64.exe";
    write(pcsx2, "exe");
    write(root / L"Emulation" / L"tools" / L"launchers" / L"pcsx2.ps1",
          "$emulatorFile = \"" + text_encoding::utf8(pcsx2.generic_wstring()) + "\"\r\nemulatorInit\r\n");
    const auto emulators_folder = root / L"AppData" / L"EmuDeck" / L"Emulators";
    write(emulators_folder / L"RetroArch" / L"retroarch.exe", "exe");
    write(emulators_folder / L"vita3k" / L"Vita3K.exe", "exe");
    const auto roms = root / L"Emulation" / L"roms";
    write(roms / L"ps2" / L"Okami.iso", "iso");
    write(roms / L"snes" / L"Super Metroid.sfc", "rom");
    write(roms / L"psvita" / L"PCSE00000" / L"eboot.bin", "elf");
    const auto manual = root / L"Elsewhere" / L"pcsx2-nightly.exe";
    write(manual, "exe");
    emulation_scan::Environment environment;
    environment.windows = true; environment.registry = false;
    environment.home = root; environment.app_data = root / L"AppData";
    environment.system_root = L"C:\\Windows";
    environment.program_dirs = {root / L"Program Files"};

    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.boundary_feedback_ = [] {};
    app.settings_.launch_animation = false; app.settings_.tour_done = true;
    app.settings_.glance = app.settings_.companion = false;
    app.emulation_environment_ = [environment] { return environment; };
    std::vector<std::filesystem::path> picked;
    std::filesystem::path answer = manual;
    app.pick_path_ = [&](HWND, bool, const std::filesystem::path& initial) { picked.push_back(initial); return answer; };
    if (!app.renderer_.initialize(window)) return 9950;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        if (!count || count >= 4096) { app.paint(); return true; }
        app.notifications_.clear();
        app.settings_motion_.valid = false;
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto settle = [&] { for (int i = 0; i < 30; ++i) { app.last_frame_ -= std::chrono::milliseconds(50); app.tick(); } };
    // The scan's worker answers through the window's queue.
    const auto scanned = [&] {
        const auto end = GetTickCount64() + 10000;
        do {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE))
                app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (app.emulation_setup_ && !app.rom_scanning_) return true;
            Sleep(5);
        } while (GetTickCount64() < end);
        return false;
    };
    const auto rowOf = [&](Id id, const std::string& key = {}) -> const Row* {
        const auto row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& r) { return r.id == id && (key.empty() || r.key == key); });
        return row == app.settings_rows_.end() ? nullptr : &*row;
    };
    const auto select = [&](Id id, const std::string& key = {}) {
        const auto* row = rowOf(id, key);
        if (!row) return false;
        app.settings_state_.selected[app.settings_state_.category] = static_cast<int>(row - app.settings_rows_.data());
        app.settings_state_.options = true; app.settings_state_.editing = false; app.ensureSettingVisible();
        return true;
    };
    auto library = std::make_unique<LibraryMessage>(); library->account = 1; library->games = {Game{620, L"Portal 2"}};
    app.onLibrary(std::move(library));
    app.settings_.emulation_roms = roms;
    app.settings_.emulation_source = AppSettings::EmulationSource::roms;
    app.startRomScan();
    if (!scanned() || app.emulation_setup_->paths.roms != roms || app.rom_library_.size() != 3) return 9951;

    // Emulacja, a category of its own: opened as the old page was, it lists the systems with games.
    const auto onEmulation = [&] { return app.settings_state_.category == static_cast<int>(Category::emulation) && !app.settings_state_.subpage(); };
    app.pc_scanning_ = false;
    app.openSettingsPage(Page::emulation);
    if (!onEmulation() || !rowOf(Id::emulation) || !rowOf(Id::emulation_source) || !rowOf(Id::emulation_folder)) return 9953;
    const auto* ps2 = rowOf(Id::emulation_system, "ps2");
    const auto* snes = rowOf(Id::emulation_system, "snes");
    const auto* vita = rowOf(Id::emulation_system, "psvita");
    if (!ps2 || !snes || !vita || ps2->value != L"PCSX2" || ps2->description.find(L"Skrypt EmuDecka (pcsx2.ps1)") == std::wstring::npos ||
        vita->value != L"Vita3K" || !rowOf(Id::emulation_more)) return 9954;
    // RetroArch without snes9x_libretro: the system says the core is missing.
    if (snes->value != L"Brak rdzenia" || snes->description.find(L"brak rdzenia snes9x_libretro") == std::wstring::npos) return 9955;
    if (rowOf(Id::emulation_folder)->description.find(roms.wstring()) == std::wstring::npos) return 9956;
    // Each system its console's logo (assets/systems); a folder without one RetroArch's.
    if (ps2->logo != L"ps2.png" || snes->logo != L"snes.png" || vita->logo != L"psvita.png") return 19976;
    if (system_logos::file(L"genesis", L"Mega Drive") != L"genesis.png" || system_logos::file(L"megadrivejp", L"Mega Drive") != L"megadrive.png" ||
        system_logos::file(L"PSX", L"PS1") != L"psx.png" || system_logos::file(L"xyz", L"Retro") != L"retroarch.png" ||
        system_logos::file(L"fbneo", L"Arcade") != L"fbneo.png" || system_logos::file(L"mame", L"Arcade") != L"mame.png") return 19977;
    // Dodatkowy folder ROM-ów (another drive): the same system folders; its games join, Usuń drops them.
    {
        const auto second = root / L"Drive2" / L"roms";
        write(second / L"snes" / L"Chrono Trigger.sfc", "rom");
        write(second / L"gba" / L"Metroid Fusion.gba", "rom");
        if (!rowOf(Id::emulation_folder_add) || rowOf(Id::emulation_folder_extra)) return 9994;
        app.settings_.emulation_roms_extra = {second, roms}; // The main folder again: not scanned twice.
        app.startRomScan();
        if (!scanned() || app.rom_library_.size() != 5) return 9995;
        app.buildSettingsRows();
        const auto key = text_encoding::utf8Lenient(second.wstring());
        if (!select(Id::emulation_folder_extra, key) || rowOf(Id::emulation_folder_extra, key)->value != tr(L"Usuń")) return 9996;
        app.settingsActivate(); // Asks first.
        if (rowOf(Id::emulation_folder_extra, key)->value != tr(L"Potwierdź") || !capture(L"emulation-folder-confirm.png")) return 9997;
        app.settingsActivate();
        if (app.settings_.emulation_roms_extra != std::vector<std::filesystem::path>{roms}) return 9997;
        if (!scanned() || app.rom_library_.size() != 3) return 9998;
        app.settings_.emulation_roms_extra.clear(); app.buildSettingsRows();
        if (rowOf(Id::emulation_folder_extra)) return 9999;
    }
    settle();
    if (!capture(L"emulation-page.png") || !select(Id::emulation_setup)) return 9957;
    settle();
    if (!capture(L"emulation-page-top.png")) return 9957;
    if (!select(Id::emulation_system, "snes")) return 9957; // Down to the systems.
    settle();
    if (!capture(L"emulation-page-systems.png")) return 9957;
    // The other systems fold below; unfolded, PS4 and ScummVM are there too.
    if (!select(Id::emulation_more)) return 9958;
    app.settingsActivate();
    if (!rowOf(Id::emulation_system, "ps4") || !rowOf(Id::emulation_system, "scummvm") || rowOf(Id::emulation_system, "ps4")->indent != 1) return 9958;
    if (!rowOf(Id::emulation_system, "ps5") || !rowOf(Id::emulation_system, "switch2")) return 19950;
    if (!select(Id::emulation_system, "ps4")) return 9958;
    settle();
    if (!capture(L"emulation-page-other.png")) return 9958;

    // SNES's page: RetroArch, where it is and the core it lacks, the command with the core.
    if (!select(Id::emulation_system, "snes")) return 9959;
    app.settingsActivate();
    if (!app.settings_state_.at(Page::emulation_system) || !rowOf(Id::emulation_detected) ||
        rowOf(Id::emulation_detected)->title.find(L"brak rdzenia snes9x_libretro") == std::wstring::npos ||
        rowOf(Id::emulation_detected)->description.find(L"Pobierz go w RetroArch") == std::wstring::npos ||
        rowOf(Id::emulation_detected)->description.find(L"snes9x_libretro.dll") == std::wstring::npos ||
        rowOf(Id::emulation_preview)->description.find(L"snes9x_libretro.dll") == std::wstring::npos) return 9960;
    settle();
    if (!capture(L"emulation-system-core.png")) return 9961;
    // With the core it is RetroArch again.
    write(emulators_folder / L"RetroArch" / L"cores" / L"snes9x_libretro.dll", "dll");
    app.buildSettingsRows();
    if (rowOf(Id::emulation_detected)->title.find(L"brak rdzenia") != std::wstring::npos ||
        rowOf(Id::emulation_detected)->description.find(L"Pobierz go") != std::wstring::npos) return 9962;
    app.back();
    if (!onEmulation() || app.settings_state_.at(Page::emulation_system) || rowOf(Id::emulation_system, "snes")->value != L"RetroArch") return 9963;

    // PS2's page: the emulator, how it was found, Program, the arguments' help and the command.
    if (!select(Id::emulation_system, "ps2")) return 9964;
    app.settingsActivate();
    const auto* choice = rowOf(Id::emulation_emulator);
    if (!choice || choice->choices.size() != 2 || choice->choices[1].key != L"pcsx2" || choice->choices[1].label != L"PCSX2 · znaleziony" ||
        !rowOf(Id::emulation_program) || rowOf(Id::emulation_program_reset) || !rowOf(Id::emulation_arguments)) return 9965;
    const auto* arguments = rowOf(Id::emulation_arguments);
    if (arguments->value != L"Domyślne" || arguments->description.find(L"Domyślnie: bez parametrów") == std::wstring::npos ||
        arguments->description.find(L"%ROM% = plik gry") == std::wstring::npos || arguments->description.find(L"%CORE%") != std::wstring::npos) return 9966;
    if (rowOf(Id::emulation_preview)->description.find(L"powershell.exe") == std::wstring::npos ||
        rowOf(Id::emulation_preview)->description.find(L"pcsx2.ps1") == std::wstring::npos) return 9967;
    settle();
    if (!capture(L"emulation-system.png")) return 9968;
    // Program → Wybierz…: the picker starts at the program found; the one picked is kept and found by hand.
    if (!select(Id::emulation_program)) return 9969;
    app.settingsActivate();
    if (picked.size() != 1 || picked.back() != pcsx2.lexically_normal() || app.settings_.emulator_overrides["pcsx2"].program != manual) return 9970;
    if (!scanned() || !rowOf(Id::emulation_program_reset) || rowOf(Id::emulation_program)->description != manual.wstring() ||
        rowOf(Id::emulation_detected)->title.find(L"Wskazany ręcznie") == std::wstring::npos) return 9971;
    const auto ps2_game = std::find_if(app.rom_library_.begin(), app.rom_library_.end(), [](const Game& g) { return g.platform == L"PS2"; });
    if (ps2_game == app.rom_library_.end() || ps2_game->play_action->target != manual.lexically_normal().wstring() ||
        ps2_game->play_action->arguments.find(L"-batch -fullscreen") == std::wstring::npos) return 9972;
    if (!capture(L"emulation-system-manual.png")) return 9973;
    // Przywróć wykrywanie: EmuDeck's launcher again.
    if (!select(Id::emulation_program_reset)) return 9974;
    app.settingsActivate();
    if (!scanned() || app.settings_.emulator_overrides.contains("pcsx2") || rowOf(Id::emulation_program_reset) ||
        rowOf(Id::emulation_detected)->title.find(L"Skrypt EmuDecka") == std::wstring::npos) return 9975;
    // A per-system ROM folder replaces the old games and updates the system count.
    const auto own_roms = root / L"Separate drive" / L"PS2 games";
    write(own_roms / L"New Game.iso", "iso");
    if (!select(Id::emulation_system_folder) || rowOf(Id::emulation_system_folder_reset)) return 19951;
    answer.clear(); app.settingsActivate(); // Cancel keeps the original source.
    if (!app.settings_.system_roms.empty()) return 19952;
    answer = own_roms; app.settingsActivate();
    if (!scanned() || app.settings_.system_roms["ps2"] != own_roms || picked.back() != roms / L"ps2" ||
        app.rom_system_counts_[L"ps2"] != 1 || app.rom_library_.size() != 3 || !rowOf(Id::emulation_system_folder_reset)) return 19953;
    for (const auto& game : app.rom_library_) if (game.platform == L"PS2" && game.name != L"New Game") return 19954;
    settle();
    if (!capture(L"emulation-system-rom-folder.png")) return 19955;
    if (!select(Id::emulation_system_folder_reset)) return 19956;
    app.settingsActivate();
    if (!scanned() || !app.settings_.system_roms.empty() || rowOf(Id::emulation_system_folder_reset)) return 19957;
    for (const auto& game : app.rom_library_) if (game.platform == L"PS2" && game.name != L"Okami") return 19958;
    // Szukaj gier ponownie: the folder read again (a game copied in meanwhile), with what the system holds now.
    {
        const auto added = roms / L"ps2" / L"Second Game.iso";
        write(added, "iso");
        if (!select(Id::emulation_system_rescan)) return 19959;
        const auto notices = app.notifications_.size();
        app.settingsActivate();
        if (!scanned() || app.rom_system_counts_[L"ps2"] != 2 || app.notifications_.size() != notices + 1 ||
            app.notifications_.back().subtitle != L"Gier: 2" || rowOf(Id::emulation_system_rescan)->description.find(L"Gier: 2") != 0) return 19960;
        settle();
        if (!capture(L"emulation-system-rescan.png")) return 19961;
        std::error_code gone;
        std::filesystem::remove(added, gone);
        app.settingsActivate();
        if (!scanned() || app.rom_system_counts_[L"ps2"] != 1) return 19962;
    }
    // A system's games (its tile's grid in Tryb TV) show the player's own title from Edytuj metadane.
    {
        const auto okami = std::find_if(app.rom_library_.begin(), app.rom_library_.end(), [](const Game& g) { return g.platform == L"PS2"; });
        if (okami == app.rom_library_.end()) return 19963;
        const auto key = gameKey(*okami);
        app.metadataOverride(*okami); // The saved overrides read first, as the dialog does.
        metadata::Override own; own.title = L"Okami HD";
        app.metadata_overrides_.set(key, own);
        app.buildShelves();
        const auto& ps2_games = app.platform_games_[L"PS2"];
        if (std::none_of(ps2_games.begin(), ps2_games.end(), [&](const Game& g) { return gameKey(g) == key && g.name == L"Okami HD"; })) return 19964;
        app.metadata_overrides_.erase(key);
        app.buildShelves();
    }
    app.back();

    // PS1's emulator chosen by hand: RetroArch (not found: its page says so), then automatic again.
    if (!select(Id::emulation_system, "psx")) {
        if (!select(Id::emulation_more)) return 9976;
        app.settingsActivate();
        if (!select(Id::emulation_system, "psx")) return 9976;
    }
    app.settingsActivate();
    if (!select(Id::emulation_emulator)) return 9977;
    app.settings_state_.editing = true; app.settings_state_.choice = 2; // DuckStation, RetroArch: the second.
    if (!app.emulationSettingsChoose(*rowOf(Id::emulation_emulator)) || app.settings_.system_emulator["psx"] != "retroarch") return 9978;
    if (!scanned()) return 9979;
    app.buildSettingsRows();
    if (rowOf(Id::emulation_emulator)->value != L"RetroArch") return 9979;
    app.settings_state_.editing = true; app.settings_state_.choice = 0;
    app.emulationSettingsChoose(*rowOf(Id::emulation_emulator));
    if (app.settings_.system_emulator.contains("psx") || !scanned()) return 9980;
    for (int i = 0; i < 8 && app.settingsOpen(); ++i) app.back();
    if (app.settingsOpen()) return 9980;

    // Dodaj grę → Wskaż folder: one game's folder, a ROM folder, a folder of games.
    const auto ps3 = root / L"Games" / L"Demon's Souls";
    write(ps3 / L"PS3_GAME" / L"USRDIR" / L"EBOOT.BIN", "elf");
    app.openCustomEditor({}, ui::Item::pick_folder);
    if (!app.customEditorOpen() || app.custom_editor_.focus != ui::Item::pick_folder) return 9981;
    if (!capture(L"emulation-add-folder.png")) return 9982;
    answer = ps3;
    app.customEditorAccept();
    if (!app.customEditorOpen() || app.custom_editor_.fields[ui::file_field].find(L"EBOOT.BIN") == std::wstring::npos ||
        app.custom_editor_.fields[ui::platform_field] != L"PS3" || app.custom_editor_.fields[ui::name_field] != L"Demon's Souls") return 9983;
    if (!capture(L"emulation-add-folder-ps3.png")) return 9984;
    app.closeCustomEditor();
    // A ROM folder: it becomes the ROM folder of Emulacja, scanned at once.
    const auto other_roms = root / L"Other" / L"roms";
    write(other_roms / L"gba" / L"Metroid Fusion.gba", "rom");
    write(other_roms / L"n64" / L"Mario 64.z64", "rom");
    app.openCustomEditor({}, ui::Item::pick_folder);
    answer = other_roms;
    app.customEditorAccept();
    if (app.customEditorOpen() || app.settings_.emulation_roms != other_roms || app.settings_.emulation_source != AppSettings::EmulationSource::roms) return 9985;
    if (!scanned() || app.rom_library_.size() != 2 || app.emulation_setup_->paths.roms != other_roms) return 9986;
    // A folder of games (two programs in their own folders): the DRM-free catalogue keeps it.
#ifdef _WIN32
    wchar_t system_directory[MAX_PATH]{};
    GetSystemDirectoryW(system_directory, MAX_PATH);
    const auto program = std::filesystem::path(system_directory) / L"where.exe";
#else
    // A Windows program, as small as one can be: PE32+ for AMD64 with a window.
    const auto program = root / "program.exe";
    {
        std::string bytes(300 * 1024, '\0');
        const auto at = [&](size_t offset, std::initializer_list<int> values) { for (const int value : values) bytes[offset++] = static_cast<char>(value); };
        at(0, {'M', 'Z'}); at(0x3C, {0x80}); at(0x80, {'P', 'E', 0, 0, 0x64, 0x86}); at(0x96, {0x22}); at(0x98, {0x0b, 0x02}); at(0x98 + 68, {2});
        std::ofstream(program, std::ios::binary) << bytes;
    }
#endif
    const auto games = root / L"PC Games";
    for (const auto* name : {L"Alpha", L"Beta"}) {
        std::filesystem::create_directories(games / name);
        std::filesystem::copy_file(program, games / name / (std::wstring(name) + L".exe"), error);
    }
    app.openCustomEditor({}, ui::Item::pick_folder);
    answer = games;
    app.customEditorAccept();
    if (app.customEditorOpen() || std::find(app.drm_catalog_.roots.begin(), app.drm_catalog_.roots.end(), games) == app.drm_catalog_.roots.end()) return 9987;
    if (app.drm_stop_) app.drm_stop_->store(true);
    // A folder with nothing in it: the editor stays and says why.
    const auto empty = root / L"Empty";
    std::filesystem::create_directories(empty);
    app.openCustomEditor({}, ui::Item::pick_folder);
    answer = empty;
    app.customEditorAccept();
    if (!app.customEditorOpen() || app.custom_editor_.error != L"W tym folderze nie ma gry ani ROM-ów.") return 9988;
    app.closeCustomEditor();

    // The desktop window: the same page and a system's page as its own dialog.
    app.settings_.emulation_roms = roms;
    app.startRomScan();
    if (!scanned()) return 9989;
    app.desktop_mode_ = true;
    app.audio_.setDesktop(true);
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(Category::library));
    app.buildSettingsRows();
    app.openSettingsPage(Page::emulation, std::to_string(static_cast<int>(Page::emulation)));
    if (!onEmulation() || !rowOf(Id::emulation_system, "ps2")) return 9990;
    settle();
    if (!capture(L"emulation-page-desktop.png")) return 9991;
    app.openSettingsPage(Page::emulation_system, "ps2");
    if (!app.settings_state_.at(Page::emulation_system) || !rowOf(Id::emulation_preview)) return 9992;
    settle();
    if (!capture(L"emulation-system-desktop.png")) return 9993;
    app.back();
    // Independent manual-only systems, even without a global ROM folder.
    app.settings_.emulation_roms.clear();
    for (const auto* system : {"ps5", "switch2"}) {
        app.openSettingsPage(Page::emulation_system, system);
        if (!rowOf(Id::emulation_program) || rowOf(Id::emulation_emulator) || !rowOf(Id::emulation_system_folder)) return 19959;
        answer = manual;
        if (!select(Id::emulation_program)) return 19960;
        app.settingsActivate();
        if (!scanned() || app.settings_.emulator_overrides[system].program != manual) return 19961;
        const auto folder = root / L"Standalone" / text_encoding::wideLenient(system);
        write(folder / (std::string(system) == "ps5" ? L"Sample/eboot.bin" : L"Sample.nsp"), "rom");
        answer = folder;
        if (!select(Id::emulation_system_folder)) return 19962;
        app.settingsActivate();
        if (!scanned() || !app.romLibraryActive() || !app.emulation_setup_->paths.roms.empty() ||
            app.rom_system_counts_[text_encoding::wideLenient(system)] != 1) return 19963;
        settle();
        if (!capture(std::string(system) == "ps5" ? L"emulation-ps5-desktop.png" : L"emulation-switch2-desktop.png")) return 19964;
        app.back();
        const auto* system_row = rowOf(Id::emulation_system, system);
        if (!system_row || system_row->description.find(L"Gry: 1") == std::wstring::npos || system_row->indent) return 19965;
    }
    if (app.rom_library_.size() != 2) return 19966;
    for (int i = 0; i < 8 && app.settingsOpen(); ++i) app.back();
    app.desktop_mode_ = false;
    // Emulator per gra (Opcje uruchamiania's "Emulator"): Automatycznie, the system's emulators found here and
    // "Inny program…" (picked: this game's own program); the system's games keep theirs.
    {
        const auto okami = std::find_if(app.rom_library_.begin(), app.rom_library_.end(), [](const Game& g) { return g.platform == L"Switch 2"; });
        if (okami == app.rom_library_.end()) return 19970;
        const auto game = *okami;
        const auto system_target = game.play_action->target;
        const auto choices = app.gameEmulatorChoices(game);
        if (choices.size() < 2 || !choices.back().pick || app.gameEmulatorIndex(game, choices) != 0 || !app.gameEmulatorEditable(game)) return 19971;
        const auto own = root / L"Separate drive" / L"switch2-nightly.exe";
        write(own, "exe");
        app.setGameEmulator(game, LibraryState::GameEmulator{{}, own.wstring()});
        const auto key = gameKey(game);
        const auto started = [&]() -> const Game* {
            const auto found = std::find_if(app.rom_library_.begin(), app.rom_library_.end(), [&](const Game& g) { return gameKey(g) == key; });
            return found == app.rom_library_.end() ? nullptr : &*found;
        };
        if (!app.library_state_.game_emulators.contains(key) || app.library_state_.game_emulators[key].program != own.wstring() ||
            !started() || started()->play_action->target != own.wstring()) return 19972;
        // A program named after an emulator starts with that emulator's arguments, not the system's
        // (Ryujinx.exe: --fullscreen; Eden's -f -g would take the game's path as the graphics backend).
        const auto ryujinx = root / L"Separate drive" / L"ryujinx-1.3.3-win_x64" / L"publish" / L"Ryujinx.exe";
        write(ryujinx, "exe");
        app.setGameEmulator(game, LibraryState::GameEmulator{{}, ryujinx.wstring()});
        if (!started() || started()->play_action->target != ryujinx.wstring() ||
            started()->play_action->arguments != L"--fullscreen \"" + game.rom.wstring() + L"\"") return 19987;
        app.setGameEmulator(game, LibraryState::GameEmulator{{}, own.wstring()});
        // Its details' "…" has no Emulator row (Opcje uruchamiania holds it).
        app.back(); app.openDetails(*started()); app.detail_action_ = 1; app.enterDown(false); app.enterUp();
        const auto menu = app.menuRows();
        if (!app.menu_open_ || !menu.launch || context_menu::row(context_menu::Item::launch, menu) < 0) return 19973;
        settle();
        if (!capture(L"emulation-game-emulator-menu.png")) return 19974;
        app.dismissMenu(); app.back();
        app.setGameEmulator(game, std::nullopt); // Automatycznie: the system's again.
        const auto back = std::find_if(app.rom_library_.begin(), app.rom_library_.end(), [&](const Game& g) { return gameKey(g) == key; });
        if (app.library_state_.game_emulators.contains(key) || back == app.rom_library_.end() || back->play_action->target != system_target) return 19975;
        // Opcje uruchamiania of the same game: "Emulator" first among its options, kept until Zapisz; the line
        // under the title says what starts it.
        app.openLaunchEditor(*back, custom_game_ui::Tab::launch);
        auto& editor = app.custom_editor_;
        if (!app.customEditorOpen() || editor.target != custom_game_ui::Target::other || editor.options.empty() ||
            editor.options[0].kind != custom_game_ui::Option::Kind::emulator || editor.focus != custom_game_ui::Item::option ||
            editor.managed.empty()) return 19976;
        settle();
        if (!capture(L"emulation-game-launch-options.png")) return 19977;
        app.desktop_mode_ = true; editor.desktop = true; // The desktop window's dialog: the same options.
        const bool desktop_shot = capture(L"emulation-game-launch-options-desktop.png");
        app.desktop_mode_ = false; editor.desktop = false;
        if (!desktop_shot) return 19981;
        // Up from the first item returns to the tabs; Down re-enters; step to Emulator and Enter opens the dropdown.
        app.customEditorKey(VK_UP, false);
        if (editor.focus != custom_game_ui::Item::tab_launch) return 19978;
        app.customEditorKey(VK_DOWN, false);
        if (editor.focus != custom_game_ui::Item::option) return 19978;
        for (int tries = 0; tries < 5 && editor.options[static_cast<size_t>(editor.option)].kind != custom_game_ui::Option::Kind::emulator; ++tries)
            app.customEditorKey(VK_DOWN, false);
        answer = own;
        app.customEditorKey(VK_RETURN, false); // Opens the emulator dropdown list.
        if (!editor.dropdown.open || editor.dropdown.chosen != editor.dropdown.focus) return 19982;
        if (!capture(L"emulation-game-emulator-list.png")) return 19983;
        while (editor.dropdown.focus + 1 < static_cast<int>(editor.dropdown.items.size()))
            app.customEditorKey(VK_DOWN, false); // Step down to "Inny program…".
        app.customEditorKey(VK_RETURN, false); // Picks it: auto-saved immediately on selection.
        if (!app.library_state_.game_emulators.contains(key) || editor.options[0].value != own.filename().wstring()) return 19979;
        app.customEditorSave();
        if (app.customEditorOpen() || app.library_state_.game_emulators[key].program != own.wstring()) return 19980;
        app.setGameEmulator(game, std::nullopt);
        // The desktop window's dialog: a click on the row opens the list, a click on "Inny program…" the picker and auto-saves it.
        {
            app.desktop_mode_ = true;
            app.openLaunchEditor(*back, custom_game_ui::Tab::launch);
            editor.desktop = true;
            const float scale = app.renderer_.desktopViewport().scale;
            const auto click = [&](desktop_ui::SheetHit wanted) {
                app.paint();
                const auto& spots = app.renderer_.desktopModalHotspots();
                const auto spot = std::find_if(spots.begin(), spots.end(), [&](const auto& s) { return s.hit == wanted; });
                if (spot == spots.end()) return false;
                app.desktopModalClick((spot->rect.left + spot->rect.right) * 0.5f * scale, (spot->rect.top + spot->rect.bottom) * 0.5f * scale, false);
                return true;
            };
            using HitKind = desktop_ui::SheetHit::Kind;
            if (!click({HitKind::action, static_cast<int>(custom_game_ui::Item::option), 0}) || !editor.dropdown.open || editor.dropdown.items.size() < 2) return 19984;
            const bool list_shot = capture(L"emulation-game-emulator-list-desktop.png");
            const int other = static_cast<int>(editor.dropdown.items.size()) - 1; // "Inny program…" comes last.
            answer = own;
            if (!list_shot || !click({HitKind::dropdown_item, other}) || editor.dropdown.open || editor.options[0].value != own.filename().wstring()) return 19985;
            app.closeCustomEditor();
            app.desktop_mode_ = false;
            if (!app.library_state_.game_emulators.contains(key) || app.library_state_.game_emulators[key].program != own.wstring()) return 19986; // Auto-saved on pick.
        }
    }
    std::filesystem::remove_all(root, error);
    return 0;
}
