// Konfiguracja emulacji: the wizard's card from the layout to the end, in Tryb TV and the desktop window, with a
// computer of its own and nothing downloaded.
int LauncherUiTest::emulatorSetup(HWND window) {
    using namespace recomps_ui;
    namespace fs = std::filesystem;
    using Step = launcher_state::EmulatorSetup::Step;
    const auto root = fs::temp_directory_path() / ("launchme-emusetup-ui-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    const auto put = [](const fs::path& file, std::string_view bytes) {
        std::error_code failed; fs::create_directories(file.parent_path(), failed);
        std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    };
    put(root / "home" / "Gry" / "roms" / "snes" / "Latawce.sfc", "x");
    const auto step = std::make_shared<std::atomic_int>(0);
    Launcher app;
    app.hwnd_ = window; app.execute_ = fakeExecute;
    app.browse_ = [](const std::wstring& url) { dispatched.push_back(url); };
    app.settings_.launch_animation = false; app.settings_.glance = app.settings_.companion = false;
    app.settings_.emulation_roms.clear();
    app.emulation_environment_ = [root] {
        emulation_scan::Environment computer;
#ifndef _WIN32
        computer.windows = false;
#endif
        computer.registry = false;
        computer.home = root / "home"; computer.app_data = root / "home" / "config"; computer.local_app_data = root / "home" / "data";
        return computer;
    };
    app.pick_path_ = [root](HWND, bool, const fs::path&) { return root / "home" / "Gry" / "roms"; };
    app.recomp_services_ = [step](std::function<bool()> cancelled, std::function<void(const recomp::Progress&)> progress) {
        recomp::Services services;
        services.cancelled = cancelled; services.progress = progress; services.now = [] { return int64_t{1}; };
        services.fetch = [step, cancelled, progress](const std::wstring&) { // Every project is unreachable, after a while.
            recomp::Progress half; half.done = 60; half.total = 100;
            Sleep(130); progress(half);
            while (step->load() < 1 && !cancelled()) Sleep(5);
            HttpResponse none; none.status = 503; return none;
        };
        services.download = [](const std::wstring&, const fs::path&, const std::function<void(uint64_t)>&) { return false; };
        services.unpack = [](const fs::path&, const fs::path&) { return false; };
        return services;
    };
    if (!app.renderer_.initialize(window)) return 27000;
    const auto pumpFor = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 1500; ++i) {
            MSG message{};
            while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
            if (done()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto capture = [&](const std::wstring& name) {
        wchar_t folder[4096]{};
        const bool wanted = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096) != 0;
        for (const bool desktop : {false, true}) { // The same moment in both faces.
            app.desktop_mode_ = desktop;
            if (desktop) app.buildDesktopSidebar();
            for (int i = 0; i < (wanted ? 20 : 1); ++i) { app.paint(); if (wanted) Sleep(20); }
            if (wanted && !app.renderer_.captureForTest(fs::path(folder) / (name + (desktop ? L"-desktop.png" : L".png")), [&] { app.paint(); })) return false;
        }
        app.desktop_mode_ = false;
        return true;
    };
    auto& w = app.emu_setup_;
    const auto button = [&](Act act) { for (int i = 0; i < static_cast<int>(w.ui.buttons.size()); ++i) if (w.ui.buttons[static_cast<size_t>(i)].act == act && w.ui.buttons[static_cast<size_t>(i)].enabled) return i; return -1; };
    const auto press = [&](Act act) { const int at = button(act); if (at < 0) return false; w.ui.focus = at; app.emuSetupKey(VK_RETURN, false); return true; };

    // From its row at the top of Emulacja.
    app.openSettings(); app.settings_state_.selectCategory(static_cast<int>(settings_ui::Category::library)); app.buildSettingsRows();
    app.openSettingsPage(settings_ui::Page::emulation);
    const auto row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [](const auto& one) { return one.id == settings_ui::Id::emulation_setup; });
    if (row == app.settings_rows_.end()) return 27001;
    const settings_ui::Row entry = *row;
    if (!pumpFor([&] { return !app.rom_scanning_ && !app.bios_scanning_; }) || !capture(L"emulator-setup-settings")) return 27031;
    if (!app.emulationSettingsActivate(entry) || !app.emuSetupOpen() || app.topModal() != Launcher::Modal::emulator_setup) return 27002;
    if (!pumpFor([&] { return !w.looking; }) || !w.found || !w.found->paths.roms.empty()) return 27003;
    if (w.ui.rail.size() != 5 || w.ui.focus != focus_rows || !capture(L"emulator-setup-start")) return 27004;

    // The first step by the pad: down to the second row, up to the first, A takes it, B comes back.
    {
        const auto foreground = app.overlay_backend_.foreground;
        app.overlay_backend_.foreground = [window] { return window; };
        PadReading pad{true, L"emulator-setup-fixture"}; app.controller(pad);
        const auto tap = [&](WORD buttons) { pad.buttons = buttons; app.controller(pad); pad.buttons = 0; app.controller(pad); };
        tap(XINPUT_GAMEPAD_DPAD_DOWN);
        if (w.ui.focus != focus_rows + 1) return 27041;
        tap(XINPUT_GAMEPAD_DPAD_UP);
        if (w.ui.focus != focus_rows) return 27042;
        tap(XINPUT_GAMEPAD_A);
        if (w.step != Step::systems) return 27043;
        tap(XINPUT_GAMEPAD_B);
        if (w.step != Step::start || !app.emuSetupOpen()) return 27044;
        w.ui.focus = focus_rows;
        app.overlay_backend_.foreground = foreground;
    }

    // Launchme sets everything up: the consoles, one switched off and on again, another folder.
    app.emuSetupKey(VK_RETURN, false);
    if (w.step != Step::systems || w.base != root / "home" / "Emulation" || w.chosen.empty() || w.chosen.contains(L"shadps4")) return 27005;
    if (!capture(L"emulator-setup-consoles")) return 27006;
    const auto before = w.chosen;
    app.emuSetupAct(Act::option, 0);
    if (w.chosen.contains(L"retroarch")) return 27007;
    app.emuSetupAct(Act::option, 0);
    if (w.chosen != before) return 27008;
    app.emuSetupAct(Act::root, 0);
    if (w.base != root / "home" / "Gry" || w.roms != root / "home" / "Gry" / "roms") return 27009;
    // The pointer reaches the same rows and nothing between them.
    const auto layout = app.emuSetupLayout();
    const auto second = layout.row(w.ui, w.ui.first + 1);
    if (layout.hit(w.ui, second.left + 20, second.top + 20) != focus_rows + w.ui.first + 1 || layout.hit(w.ui, layout.stage().left + 20, layout.stage().top + 20) != -2) return 27010;

    // BIOS files: Sony's page for the console's own software; one found in a folder.
    if (!press(Act::start) || w.step != Step::bios || w.ui.rows.size() < 5) return 27011;
    if (!pumpFor([&] { return !app.bios_scanning_; }) || !capture(L"emulator-setup-bios")) return 27012;
    if (w.chosen.contains(L"rpcs3")) {
        dispatched.clear(); app.emuSetupAct(Act::page, 0);
        if (dispatched.size() != 1 || dispatched[0].find(L"playstation.com") == std::wstring::npos) return 27013;
    }
    std::string pup(21 * 1024 * 1024, '\0'); pup.replace(0, 5, "SCEUF");
    put(root / "home" / "Gry" / "PS3UPDAT.PUP", pup);
    if (!press(Act::input) || !w.searching || button(Act::start) >= 0) return 27014;
    if (!pumpFor([&] { return !w.searching; }) || w.firmware.size() != 1 || !w.searched || button(Act::start) < 0 || !capture(L"emulator-setup-bios-found")) return 27015;

    // The work goes on with the card closed and says how it ended.
    if (!press(Act::start) || w.step != Step::running || !w.plan) return 27016;
    if (!pumpFor([&] { return w.event.progress.done == 60; }) || !capture(L"emulator-setup-running")) return 27017;
    app.emuSetupKey(VK_ESCAPE, false);
    if (app.emuSetupOpen() || !w.plan) return 27018;
    app.openEmulatorSetup();
    if (w.step != Step::running) return 27019;
    step->store(1);
    if (!pumpFor([&] { return w.step == Step::done; }) || !w.result || w.result->cancelled || w.plan) return 27020;
    if (w.result->emulators.size() != w.chosen.size() || !fs::is_directory(root / "home" / "Gry" / "roms" / "psx") || app.settings_.emulation_roms != root / "home" / "Gry" / "roms") return 27021;
    if (button(Act::retry) < 0 || !capture(L"emulator-setup-done")) return 27022;
    step->store(0);
    if (!press(Act::retry) || !w.plan || !press(Act::cancel)) return 27023; // Stopped on the player's word.
    if (!pumpFor([&] { return w.step == Step::done; }) || !w.result->cancelled) return 27024;
    // How a run that worked ends, its emulators only named here.
    w.result = emulator_setup::Result{}; w.result->bios = 4;
    app.emuSetupStep(Step::done);
    if (button(Act::retry) >= 0 || !capture(L"emulator-setup-ready")) return 27030;
    if (!press(Act::later) || app.emuSetupOpen() || !app.settingsOpen()) return 27025;

    // A layout that is there already: used as it is, nothing chosen to install.
    app.settings_.emulation_roms.clear();
    app.openEmulatorSetup();
    if (!pumpFor([&] { return !w.looking; })) return 27026;
    app.emuSetupAct(Act::option, 1);
    if (w.step != Step::systems || w.roms != root / "home" / "Gry" / "roms" || !w.chosen.empty()) return 27027;
    app.emuSetupKey(VK_ESCAPE, false);
    if (w.step != Step::start) return 27028;
    app.emuSetupKey(VK_ESCAPE, false);
    if (app.emuSetupOpen()) return 27029;
    pumpFor([&] { return !app.rom_scanning_ && !app.bios_scanning_; });
    fs::remove_all(root, ec);
    return 0;
}
