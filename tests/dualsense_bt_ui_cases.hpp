// Obsługa DualSense przez Bluetooth: the switches under "Steam Controller bez Steam", the offer shown only for a
// DualSense that connects over Bluetooth (never over USB, never twice), and the setup's dialog in Tryb TV and the
// desktop window. The backend is a fixture: no service manager, downloads, installers or restarts.
int LauncherUiTest::dualSenseBluetooth(HWND window) {
    using namespace settings_ui;
    using dualsense_bridge::Outcome;
    using dualsense_bridge::StepKind;
    using dualsense_bridge::StepState;
    Launcher app; app.hwnd_ = window; app.execute_ = fakeExecute;
    app.foreground_ = [](HWND) { return true; };
    app.overlay_backend_.foreground = [window] { return window; };
    std::vector<PowerAction> powered;
    app.power_ = [&](PowerAction action) { powered.push_back(action); return true; };
    if (!app.renderer_.initialize(window)) return 31100;
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{}; const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        if (!count || count >= 4096) { app.paint(); return true; }
        std::filesystem::create_directories(folder);
        return app.renderer_.captureForTest(std::filesystem::path(folder) / name, [&] { app.paint(); });
    };
    const auto pump = [&] {
        MSG m{}; while (PeekMessageW(&m, window, remote_message, remote_message, PM_REMOVE))
            app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(m.lParam)));
    };
    const auto wait = [&](const auto& ready) {
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) { pump(); if (ready()) return true; Sleep(5); }
        return false;
    };

    // The fixture system: what is installed, and an installer the test steps through.
    struct Fake {
        std::mutex mutex;
        dualsense_bridge::Status status;
        std::atomic_int gate{0};     // The installer waits while 0 after reporting its first step.
        std::atomic_int outcome{0};  // 0 finished, 1 reboot, 2 failed.
        std::atomic_int installs{0};
    };
    auto fake = std::make_shared<Fake>();
    fake->status.supported = true; fake->status.bridge = true;
    app.dualsense_.backend.status = [fake] { std::lock_guard lock(fake->mutex); return fake->status; };
    app.dualsense_.backend.install = [fake](const dualsense_bridge::Report& report, const std::atomic_bool& cancel) {
        ++fake->installs;
        auto progress = dualsense_bridge::plan([&] { std::lock_guard lock(fake->mutex); return fake->status; }(), true);
        auto& usbip = *progress.find(StepKind::usbip);
        usbip.state = StepState::running; usbip.detail = L"usbip-win2 0.9.8.1"; usbip.done = 13u << 20; usbip.total = 26u << 20;
        report(progress);
        for (const auto until = GetTickCount64() + 5000; !fake->gate && !cancel && GetTickCount64() < until;) Sleep(2);
        if (cancel) { progress.outcome = Outcome::cancelled; return progress; }
        usbip.state = StepState::done; usbip.done = usbip.total = 0;
        if (fake->outcome == 2) {
            auto& hidhide = *progress.find(StepKind::hidhide);
            hidhide.state = StepState::failed; hidhide.detail = L"HidHide · 1603";
            progress.outcome = Outcome::failed; progress.error = L"Instalacja sterownika się nie powiodła.";
            return progress;
        }
        progress.find(StepKind::hidhide)->state = StepState::done;
        {
            std::lock_guard lock(fake->mutex);
            fake->status.driver = fake->status.hider = true;
            fake->status.reboot_pending = fake->outcome == 1;
        }
        auto& start = *progress.find(StepKind::start);
        if (fake->outcome == 1) { start.state = StepState::skipped; start.detail = L"Po restarcie komputera Launchme sam włączy obsługę."; progress.outcome = Outcome::reboot; }
        else { start.state = StepState::done; progress.outcome = Outcome::finished; }
        return progress;
    };

    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    library->games = {Game{31101, L"DualSense fixture"}};
    app.onLibrary(std::move(library));
    app.showCategory(0);
    app.scanning_ = false; app.startup_hold_ = false;

    // Ustawienia → Kontrolery → Zaawansowane: a single DualSense drill-down tile right under
    // "Steam Controller bez Steam"; opening it shows the BT+ switch, drivers row and DSX UDP 6969.
    app.readDualSenseStatus();
    if (!wait([&] { return app.dualsense_.status.has_value(); })) return 31101;
    app.screen_ = ScreenMode::settings;
    app.settings_state_.selectCategory(static_cast<int>(Category::gaming));
    app.buildSettingsRows();
    app.openSettingsPage(Page::controllers);
    app.settings_state_.options = true;
    const auto rowIndex = [&](Id id) {
        const auto row = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(), [&](const Row& r) { return r.id == id; });
        return row == app.settings_rows_.end() ? -1 : static_cast<int>(row - app.settings_rows_.begin());
    };
    const int steam = rowIndex(Id::steam_controller);
    if (steam < 0 || steam + 1 >= static_cast<int>(app.settings_rows_.size()) ||
        app.settings_rows_[steam + 1].control != Control::page ||
        app.settings_rows_[steam + 1].page != Page::dualsense ||
        rowIndex(Id::dualsense_bt) >= 0 || rowIndex(Id::dualsense_dsx_udp) >= 0) return 31102;
    app.revealSetting(Id::steam_controller); app.settingsMove(1);
    app.ensureSettingVisible();
    if (!capture(L"dualsense-controllers-page.png")) return 31103;
    // Open the DualSense subpage.
    app.settingsActivate();
    if (!app.settings_state_.at(Page::dualsense)) return 31102;
    const int toggle = rowIndex(Id::dualsense_bt);
    if (toggle < 0 || app.settings_rows_[toggle].control != Control::toggle || app.settings_rows_[toggle].checked ||
        rowIndex(Id::dualsense_bt_speaker) >= 0 || rowIndex(Id::dualsense_bt_setup) != toggle + 1 ||
        rowIndex(Id::dualsense_game_light) != toggle + 2 || rowIndex(Id::dualsense_dsx_udp) != toggle + 3 ||
        app.settings_rows_[toggle].description.find(tr(L"Wymaga instalacji sterowników")) == std::wstring::npos) return 31102;
    app.settings_state_.selected[app.settings_state_.category] = toggle + 1; // The drivers' row, the switch above it.
    app.ensureSettingVisible();
    if (!capture(L"dualsense-bt-settings.png")) return 31103;
    app.screen_ = ScreenMode::shelves;

    // A DualSense over USB (and the bridge's own virtual pad, a USB device too) never asks.
    const auto receive = [&](std::vector<devices::Controller> pads) {
        auto message = std::make_unique<ControllersMessage>(); message->controllers = std::move(pads);
        app.onControllers(std::move(message));
    };
    devices::Controller wired{L"\\\\?\\HID#VID_054C&PID_0CE6#usb-fixture", L"DualSense", L"USB", devices::Picture::dualsense, 70};
    wired.bluetooth = devices::bluetoothHidPath(wired.id);
    devices::Controller wireless{L"\\\\?\\HID#{00001124-0000-1000-8000-00805f9b34fb}_VID&0002054c_PID&0df2#bt-fixture", L"DualSense Edge",
                                 L"Bezprzewodowo", devices::Picture::dualsense_edge, 55};
    wireless.bluetooth = devices::bluetoothHidPath(wireless.id);
    if (wired.bluetooth || !wireless.bluetooth || !devices::bluetoothDualSense(wireless) || devices::bluetoothDualSense(wired)) return 31104;
    receive({wired});
    app.showDualSenseOffer();
    if (app.exitPromptOpen() || app.dualsense_.offer_pending) return 31105;
    // A build without the bridge's program never offers drivers it could not use.
    { std::lock_guard lock(fake->mutex); fake->status.bridge = false; }
    app.dualsense_.status.reset(); app.readDualSenseStatus();
    if (!wait([&] { return app.dualsense_.status.has_value(); })) return 31153;
    receive({wired, wireless});
    if (!wait([&] { return !app.dualsense_.offer_pending; }) || app.exitPromptOpen() || app.dualsense_.offer_shown) return 31154;
    { std::lock_guard lock(fake->mutex); fake->status.bridge = true; }
    app.dualsense_.status.reset(); app.readDualSenseStatus();
    if (!wait([&] { return app.dualsense_.status.has_value(); })) return 31155;
    receive({wired});

    const devices::Controller triton{L"triton", L"Steam Controller", L"USB", devices::Picture::steam_controller2};
    receive({triton});
    app.showDualSenseOffer();
    if (!app.exitPromptOpen() || app.prompt_kind_ != Launcher::PromptKind::steam_controller || !capture(L"steam-pad-offer.png")) return 23320;
    app.exit_prompt_ = 2;
    app.exitPromptAccept();
    if (!app.settings_.steam_controller_prompt_dismissed || app.settings_.steam_controller) return 23321;
    app.steam_offer_shown_ = false;
    app.settings_.steam_controller_prompt_dismissed = false;
    app.desktop_mode_ = true;
    app.showDualSenseOffer();
    if (app.exitPromptOpen() || app.controllerTip() != desktop_ui::PadTip::steam || !capture(L"steam-pad-banner.png")) return 23322;
    const auto box = app.desktopLayout().padDismiss();
    app.desktopActivate(app.desktopHit(box.left + 5, box.top + 5));
    if (!app.settings_.steam_controller_prompt_dismissed) return 23323;
    receive({wireless});
    if (app.exitPromptOpen() || app.controllerTip() != desktop_ui::PadTip::dualsense || !capture(L"ds-pad-banner.png")) return 23324;
    const auto tip = app.desktopLayout().padTip();
    app.desktopActivate(app.desktopHit(tip.left + 12, tip.top + 10));
    if (!app.settingsOpen() || !app.settings_state_.at(Page::dualsense) || app.settings_state_.row() != rowIndex(Id::dualsense_bt)) return 23334;
    app.screen_ = ScreenMode::shelves;
    app.dualsense_.offer_shown = false;
    receive({wired});
    app.desktop_mode_ = false;
    app.showDualSenseOffer();

    // Over Bluetooth: the offer, with Zainstaluj / Później / Nie pytaj ponownie.
    receive({wired, wireless});
    if (!app.exitPromptOpen() || app.prompt_kind_ != Launcher::PromptKind::dualsense_bt || !app.promptHasBody()) return 31106;
    if (app.dualsense_.status->ready()) return 31107; // Not installed: the first answer is Zainstaluj.
    if (!capture(L"dualsense-bt-offer.png")) return 31108;
    app.desktop_mode_ = true;
    if (!capture(L"dualsense-bt-offer-desktop.png")) return 31109;
    app.desktop_mode_ = false;
    // Później: closes; the same session never asks again, even when the pad reconnects.
    app.exitPromptKey(VK_DOWN, false); app.exitPromptKey(VK_RETURN, false);
    if (app.exitPromptOpen() || app.dualSenseSetupOpen() || app.settings_.dualsense_bt_prompt_dismissed) return 31110;
    receive({}); receive({wireless}); app.showDualSenseOffer();
    if (app.exitPromptOpen()) return 31111;
    // Nie pytaj ponownie (a new session): kept in the settings, never asked again.
    app.dualsense_.offer_shown = false;
    receive({}); receive({wireless});
    if (!app.exitPromptOpen()) return 31112;
    app.exit_prompt_ = 2; app.exitPromptAccept();
    if (app.exitPromptOpen() || !app.settings_.dualsense_bt_prompt_dismissed) return 31113;
    app.dualsense_.offer_shown = false;
    receive({}); receive({wireless}); app.showDualSenseOffer();
    if (app.exitPromptOpen()) return 31114;
    // Not over another dialog: the offer waits until the layer above is gone.
    app.settings_.dualsense_bt_prompt_dismissed = false; app.dualsense_.offer_shown = false;
    app.bulk_ui_.open = true;
    receive({}); receive({wireless});
    if (app.exitPromptOpen() || !app.dualsense_.offer_pending) return 31115;
    app.bulk_ui_.open = false;
    app.showDualSenseOffer();
    if (!app.exitPromptOpen()) return 31116;

    // Zainstaluj: the setup's dialog, the topmost layer; Windows lists usbip-win2, HidHide, then the bridge.
    app.exit_prompt_ = 0; app.exitPromptAccept();
    if (!app.dualSenseSetupOpen() || app.topModal() != Launcher::Modal::dualsense_setup) return 31117;
    if (!wait([&] { return !app.dualsense_.setup.checking; })) return 31118;
    const auto& setup = app.dualsense_.setup;
    if (hostGameSystem() != GameSystem::windows) return 0; // The fixture installs Windows' drivers.
    if (setup.progress.steps.size() != 3 || setup.progress.steps[0].kind != StepKind::usbip || setup.buttons() != 2 ||
        setup.focus != 0 || !setup.primaryEnabled()) return 31119;
    {
        ViewContext context; app.inputHints(context);
        if (context.hints.empty()) return 31120;
    }
    if (!capture(L"dualsense-bt-setup.png")) return 31121;
    // Pad A on Zainstaluj: the first step runs (its download's megabytes under it).
    PadReading pad{true, L"dualsense-fixture"}; app.controller(pad);
    const auto press = [&](WORD button) { pad.buttons = button; app.controller(pad); pad.buttons = 0; app.controller(pad); };
    press(XINPUT_GAMEPAD_A);
    if (!setup.started || !wait([&] { return !setup.progress.steps.empty() && setup.progress.steps[0].state == StepState::running; })) return 31122;
    if (setup.buttons() != 1 || dualsense_setup_ui::stepDetail(setup.progress.steps[0]).find(L"13 / 26 MiB") == std::wstring::npos) return 31123;
    if (!capture(L"dualsense-bt-setup-running.png")) return 31124;
    app.desktop_mode_ = true;
    if (!capture(L"dualsense-bt-setup-running-desktop.png")) return 31125;
    app.desktop_mode_ = false;
    // Finished: the bridge turns on (it was asked from the offer) and the dialog says so with one Gotowe.
    fake->outcome = 0; fake->gate = 1;
    if (!wait([&] { return setup.progress.outcome == Outcome::finished; }) || !app.settings_.dualsense_bt_bridge || setup.buttons() != 1 ||
        std::wstring(dualsense_setup_ui::label(setup, 0)) != tr(L"Gotowe")) return 31126;
    if (!capture(L"dualsense-bt-setup-finished.png")) return 31127;
    press(XINPUT_GAMEPAD_A);
    if (app.dualSenseSetupOpen()) return 31128;
    // On: the speaker's switch appears under it and flips the setting; the drivers' row is gone.
    if (!wait([&] { return app.dualsense_.status && app.dualsense_.status->ready(); })) return 31129;
    app.screen_ = ScreenMode::settings; app.buildSettingsRows();
    if (rowIndex(Id::dualsense_bt_speaker) != rowIndex(Id::dualsense_bt) + 1 || rowIndex(Id::dualsense_bt_setup) >= 0 ||
        !app.settings_rows_[rowIndex(Id::dualsense_bt)].checked) return 31130;
    app.settings_state_.selected[app.settings_state_.category] = rowIndex(Id::dualsense_bt_speaker);
    app.ensureSettingVisible();
    app.settingsToggle(app.settings_rows_[rowIndex(Id::dualsense_bt_speaker)]);
    if (!app.settings_.dualsense_bt_speaker || !app.settings_rows_[rowIndex(Id::dualsense_bt_speaker)].checked) return 31131;
    // Its haptics strength, a choice under the speaker: 100 % until changed.
    if (rowIndex(Id::dualsense_bt_haptics) != rowIndex(Id::dualsense_bt_speaker) + 1 ||
        app.settings_rows_[rowIndex(Id::dualsense_bt_haptics)].value != L"100%") return 31178;
    if (!capture(L"dualsense-bt-settings-on.png")) return 31132;
    // Off at once, without the dialog.
    app.settingsToggle(app.settings_rows_[rowIndex(Id::dualsense_bt)]);
    if (app.settings_.dualsense_bt_bridge || app.dualSenseSetupOpen()) return 31133;

    // A driver asking for a restart: the switch stays on for after it; Później closes, Uruchom ponownie restarts.
    { std::lock_guard lock(fake->mutex); fake->status.driver = fake->status.hider = false; fake->status.reboot_pending = false; }
    app.dualsense_.status.reset(); app.readDualSenseStatus();
    if (!wait([&] { return app.dualsense_.status.has_value(); })) return 31134;
    fake->gate = 0; fake->outcome = 1;
    app.settingsToggle(app.settings_rows_[rowIndex(Id::dualsense_bt)]); // Not installed: the setup, not the switch.
    if (!app.dualSenseSetupOpen() || app.settings_.dualsense_bt_bridge) return 31135;
    if (!wait([&] { return !setup.checking; })) return 31136;
    app.dualSenseSetupKey(VK_RETURN, false);
    fake->gate = 1;
    if (!wait([&] { return setup.progress.outcome == Outcome::reboot; }) || !app.settings_.dualsense_bt_bridge || setup.buttons() != 2 ||
        std::wstring(dualsense_setup_ui::label(setup, 0)) != tr(L"Uruchom ponownie")) return 31137;
    app.desktop_mode_ = true;
    if (!capture(L"dualsense-bt-setup-reboot-desktop.png")) return 31138;
    // The desktop dialog's own buttons answer the mouse: Później (the secondary) closes, nothing restarts.
    {
        const auto& spots = app.renderer_.desktopModalHotspots();
        const auto later = std::find_if(spots.begin(), spots.end(), [](const desktop_ui::SheetHotspot& s) {
            return s.hit.kind == desktop_ui::SheetHit::Kind::row && s.hit.index == 1;
        });
        if (later == spots.end()) return 31139;
        const float scale = app.renderer_.desktopViewport().scale;
        app.click((later->rect.left + later->rect.right) * 0.5f * scale, (later->rect.top + later->rect.bottom) * 0.5f * scale, false);
    }
    app.desktop_mode_ = false;
    if (app.dualSenseSetupOpen() || !powered.empty()) return 31140;
    // The row now offers the restart itself.
    app.dualsense_.status.reset(); app.readDualSenseStatus();
    if (!wait([&] { return app.dualsense_.status && app.dualsense_.status->reboot_pending; })) return 31141;
    app.buildSettingsRows();
    if (const int row = rowIndex(Id::dualsense_bt_setup); row < 0 || app.settings_rows_[row].value != tr(L"Uruchom ponownie")) return 31142;
    app.settings_state_.selected[app.settings_state_.category] = rowIndex(Id::dualsense_bt_setup);
    app.settingsActivate();
    if (!powered.empty() || !app.dualSenseSetupOpen() || setup.focus != 1 || setup.progress.outcome != Outcome::reboot) return 31187;
    app.dualSenseSetupKey(VK_RIGHT, false);
    app.dualSenseSetupKey(VK_RETURN, false);
    if (powered.size() != 1 || powered[0] != PowerAction::restart) return 31143;

    // A failed installer: the reason, Spróbuj ponownie starts again from a fresh status, Zamknij closes.
    { std::lock_guard lock(fake->mutex); fake->status.driver = fake->status.hider = false; fake->status.reboot_pending = false; }
    app.settings_.dualsense_bt_bridge = false;
    fake->gate = 1; fake->outcome = 2;
    app.openDualSenseSetup(false);
    if (!wait([&] { return !setup.checking; })) return 31144;
    app.dualSenseSetupAccept();
    if (!wait([&] { return setup.progress.outcome == Outcome::failed; }) || setup.buttons() != 2 ||
        dualsense_setup_ui::status(setup) != tr(L"Instalacja sterownika się nie powiodła.") || app.settings_.dualsense_bt_bridge) return 31145;
    if (!capture(L"dualsense-bt-setup-failed.png")) return 31146;
    const int before = fake->installs;
    app.dualSenseSetupAccept(); // Spróbuj ponownie.
    if (!app.dualSenseSetupOpen() || setup.started || !wait([&] { return !setup.checking; })) return 31147;
    app.dualSenseSetupKey(VK_LEFT, false); app.dualSenseSetupKey(VK_RETURN, false); // Anuluj (left).
    if (app.dualSenseSetupOpen() || fake->installs != before) return 31148;
    // Closing while it runs cancels the steps after the running one; the dialog goes when it stops.
    fake->gate = 0; fake->outcome = 0;
    app.openDualSenseSetup(false);
    if (!wait([&] { return !setup.checking; })) return 31149;
    app.dualSenseSetupAccept();
    if (!wait([&] { return !setup.progress.steps.empty() && setup.progress.steps[0].state == StepState::running; })) return 31150;
    app.back();
    if (!setup.cancelling || !app.dualsense_.cancel || !app.dualsense_.cancel->load()) return 31151;
    if (!wait([&] { return !app.dualSenseSetupOpen(); }) || app.settings_.dualsense_bt_bridge) return 31152;

    // The running bridge (a fake starter, no service or pipe): switched on with the system ready it starts and
    // gets the settings; the speaker's switch goes to it live; an attached pad shows on the row and mutes the
    // duplicate DualSense toasts; an unexpected exit restarts it; off closes it.
    struct FakeBridge {
        std::mutex mutex;
        std::vector<std::string> sent;
        std::atomic_int starts{0}, closed{0};
        dualsense_bridge::LineHandler line;
        dualsense_bridge::ExitHandler exit;
        std::string last() { std::lock_guard lock(mutex); return sent.empty() ? std::string{} : sent.back(); }
        size_t count() { std::lock_guard lock(mutex); return sent.size(); }
    };
    struct FakeClient : dualsense_bridge::Client {
        std::shared_ptr<FakeBridge> bridge;
        explicit FakeClient(std::shared_ptr<FakeBridge> owner) : bridge(std::move(owner)) {}
        ~FakeClient() override { ++bridge->closed; }
        bool send(std::string_view line) override { std::lock_guard lock(bridge->mutex); bridge->sent.emplace_back(line); return true; }
    };
    auto bridge = std::make_shared<FakeBridge>();
    app.dualsense_.backend.start = [bridge](dualsense_bridge::LineHandler line, dualsense_bridge::ExitHandler exit,
                                            std::wstring&) -> std::unique_ptr<dualsense_bridge::Client> {
        { std::lock_guard lock(bridge->mutex); bridge->line = std::move(line); bridge->exit = std::move(exit); }
        if (++bridge->starts == 1) bridge->line(R"({"event":"pad_attached","mac":"AA:BB:CC:DD:EE:01","model":"dualsense","port":0})");
        return std::make_unique<FakeClient>(bridge);
    };
    const auto emit = [&](const std::string& line) { dualsense_bridge::LineHandler handler; { std::lock_guard lock(bridge->mutex); handler = bridge->line; } handler(line); };
    auto reveals = std::make_shared<std::atomic_int>(0);
    app.dualsense_.backend.reveal_leftovers = [reveals] { ++*reveals; };
    { std::lock_guard lock(fake->mutex); fake->status.driver = fake->status.hider = true; fake->status.reboot_pending = false; }
    app.dualsense_.status.reset(); app.dualsense_.status_reading = false; app.readDualSenseStatus();
    if (!wait([&] { return app.dualsense_.status && app.dualsense_.status->ready(); })) return 31156;
    if (app.dualsense_.client || bridge->starts) return 31157; // Off: nothing runs...
    // ...but pads a crashed run left hidden are given back, once a session.
    if (!wait([&] { return reveals->load() == 1; })) return 31169;
    app.syncDualSenseBridge();
    Sleep(20);
    if (reveals->load() != 1) return 31170;
    app.settings_.dualsense_bt_speaker = false;
    app.setDualSenseBridge(true);
    if (!wait([&] { return app.dualsense_.client != nullptr; }) || bridge->starts != 1) return 31158;
    if (!app.dualsense_.attached.contains("AA:BB:CC:DD:EE:01")) return 31180;
    emit(R"({"event":"pad_detached","mac":"AA:BB:CC:DD:EE:01"})");
    if (!wait([&] { return app.dualsense_.attached.empty(); })) return 31181;
    if (bridge->last() != dualsense_bridge::configureCommand({})) return 31159;
    emit(R"({"event":"ready","backend":"usbip-win2"})");
    if (!wait([&] { return bridge->count() == 2; })) return 31160; // Ready: the settings again.
    app.toggleDualSenseSpeaker();
    if (bridge->last().find(R"("speaker":true)") == std::string::npos || bridge->last().find(R"("mic":false)") == std::string::npos) return 31161;
    app.buildSettingsRows();
    if (rowIndex(Id::dualsense_bt_mic) < 0 || app.settings_.dualsense_bt_mic) return 31182;
    app.settingsToggle(app.settings_rows_[rowIndex(Id::dualsense_bt_mic)]);
    if (!app.settings_.dualsense_bt_mic || bridge->last().find(R"("mic":true)") == std::string::npos) return 31183;
    app.settingsToggle(app.settings_rows_[rowIndex(Id::dualsense_bt_mic)]);
    if (!app.settings_.dualsense_bt_speaker || bridge->last().find(R"("mic":false)") == std::string::npos) return 31184;
    // The haptics strength reaches the bridge live too.
    app.buildSettingsRows();
    app.settings_state_.choice = 4; // 200 %.
    app.settingsChoose(app.settings_rows_[rowIndex(Id::dualsense_bt_haptics)]);
    if (app.settings_.dualsense_bt_haptics != 200 || bridge->last().find(R"("haptics_gain":200)") == std::string::npos) return 31179;
    app.settings_.dualsense_bt_haptics = 100;
    emit(R"({"event":"pad_attached","mac":"AA:BB:CC:DD:EE:01","model":"dualsense","port":0})");
    if (!wait([&] { return app.dualsense_.attached.size() == 1; })) return 31162;
    app.buildSettingsRows();
    if (app.settings_rows_[rowIndex(Id::dualsense_bt)].description.find(tr(L"Działa jako pad USB")) == std::wstring::npos) return 31163;
    app.screen_ = ScreenMode::settings;
    app.settings_state_.selected[app.settings_state_.category] = rowIndex(Id::dualsense_bt);
    app.ensureSettingVisible();
    if (!capture(L"dualsense-bt-settings-attached.png")) return 31168;
    devices::Controller usb_twin{L"usb", L"DualSense", L"", devices::Picture::dualsense};
    devices::Controller other{L"x", L"Xbox", L"", devices::Picture::xbox};
    if (!app.dualSenseToastQuiet(usb_twin) || app.dualSenseToastQuiet(other)) return 31164;
    emit(R"({"event":"pad_detached","mac":"AA:BB:CC:DD:EE:01"})");
    if (!wait([&] { return app.dualsense_.attached.empty(); })) return 31165;
    // The bridge going away by itself: started again (with its settings), up to three times a minute.
    { dualsense_bridge::ExitHandler handler; { std::lock_guard lock(bridge->mutex); handler = bridge->exit; } handler(); }
    if (!wait([&] { return bridge->starts == 2 && app.dualsense_.client != nullptr; }) || bridge->closed != 1) return 31166;
    // Opcje uruchamiania, per game: "Pełna obsługa DualSense po BT", on by default while the bridge is on.
    {
        using Kind = custom_game_ui::Option::Kind;
        Game game; game.source = GameSource::gog; game.kind = GameKind::store; game.source_id = "4242"; game.name = L"Anti-cheat"; game.installed = true;
        const auto key = gameKey(game);
        custom_game_ui::State& ui = app.custom_editor_;
        app.openLaunchEditor(game, custom_game_ui::Tab::launch);
        const auto option = std::find_if(ui.options.begin(), ui.options.end(), [](const auto& o) { return o.kind == Kind::dualsense; });
        if (!app.customEditorOpen() || option == ui.options.end() || !option->on || option->label != tr(L"Pełna obsługa DualSense po BT")) return 31171;
        option->on = false; // Off for this game: saved as its opt-out bit.
        if (!capture(L"dualsense-bt-launch-options.png")) return 31177;
        if (app.customEditorFlagBits() != launch_flag::dualsense_off) return 31172;
        app.closeCustomEditor();
        app.setLaunchFlags(key, launch_flag::dualsense_off);
        // Its run: the bridge stops (the pads go back to Bluetooth), the row says why, and it returns afterwards.
        app.launchFlagsBegin(game, nullptr);
        if (app.dualsense_.client || bridge->closed != 2 || !app.dualSensePausedForGame()) return 31173;
        app.buildSettingsRows();
        if (app.settings_rows_[rowIndex(Id::dualsense_bt)].description.find(tr(L"Wyłączone na czas gry")) == std::wstring::npos) return 31174;
        app.launchFlagsEnd(key, L"Game exited");
        if (!wait([&] { return bridge->starts == 3 && app.dualsense_.client != nullptr; }) || app.dualSensePausedForGame()) return 31175;
        // The bridge off globally: not offered, and the game's choice is kept for later.
        app.settings_.dualsense_bt_bridge = false;
        app.launch_choices_.game = game;
        app.customEditorFlags(ui, game);
        if (std::any_of(ui.options.begin(), ui.options.end(), [](const auto& o) { return o.kind == Kind::dualsense; }) ||
            app.customEditorFlagBits() != launch_flag::dualsense_off) return 31176;
        app.settings_.dualsense_bt_bridge = true;
        app.setLaunchFlags(key, 0);
        ui = {};
    }
    // Off: the client closes (the real one tells the bridge to reveal the pads and stop).
    app.setDualSenseBridge(false);
    if (app.dualsense_.client || bridge->closed != 3) return 31167;
    // Already opted out at launch, then globally enabled while the game is still running.
    Game paused; paused.source = GameSource::gog; paused.source_id = "4243"; paused.name = L"Paused";
    app.setLaunchFlags(gameKey(paused), launch_flag::dualsense_off);
    app.launchFlagsBegin(paused, nullptr);
    app.setDualSenseBridge(true);
    if (!app.dualSensePausedForGame() || app.dualsense_.client_starting) return 31185;
    app.dualsense_.backend.start = [bridge](auto, auto exit, std::wstring&) {
        if (++bridge->starts == 4) exit(); // An immediate failure before start() even returns.
        return std::make_unique<FakeClient>(bridge);
    };
    app.launchFlagsEnd(gameKey(paused), L"Game exited");
    if (!wait([&] { return bridge->starts == 5 && app.dualsense_.client; })) return 31186;
    app.setDualSenseBridge(false);
    app.setLaunchFlags(gameKey(paused), 0);

    // USB+ and BT+ multi-pad gallery, per-pad LED colour options modal, direct USB HID output and DSX UDP routing.
    {
        std::mutex usb_mutex;
        std::condition_variable usb_cv;
        std::vector<std::pair<std::wstring, std::vector<uint8_t>>> usb_writes;
        app.dualsense_.direct_output.reset();
        app.dualsense_.direct_writer = [&](const std::wstring& path, std::span<const uint8_t> report) {
            { std::lock_guard lock(usb_mutex); usb_writes.emplace_back(path, std::vector<uint8_t>(report.begin(), report.end())); }
            usb_cv.notify_all();
            return true;
        };
        const auto wait_usb = [&](size_t count) {
            std::unique_lock lock(usb_mutex);
            return usb_cv.wait_for(lock, std::chrono::seconds(2), [&] { return usb_writes.size() >= count; });
        };

        // Re-enable bridge with one BT+ pad (P1) and one wired USB+ DualSense Edge (P2).
        app.dualsense_.backend.start = [bridge](dualsense_bridge::LineHandler line, dualsense_bridge::ExitHandler exit,
                                                std::wstring&) -> std::unique_ptr<dualsense_bridge::Client> {
            { std::lock_guard lock(bridge->mutex); bridge->line = std::move(line); bridge->exit = std::move(exit); }
            bridge->line(R"({"event":"pad_attached","mac":"AA:BB:CC:DD:EE:01","model":"dualsense","port":0})");
            return std::make_unique<FakeClient>(bridge);
        };
        app.setDualSenseBridge(true);
        if (!wait([&] { return app.dualsense_.client && app.dualsense_.attached.contains("AA:BB:CC:DD:EE:01"); })) return 31188;

        devices::Controller bt_pad{L"\\\\?\\HID#VID_054C&PID_0CE6#usbip-01", L"DualSense", L"USB", devices::Picture::dualsense, 82};
        bt_pad.usbip = true; bt_pad.bridge_id = L"bluetooth:aabbccddee01"; bt_pad.timing = {4, 4};
        devices::Controller usb_pad{L"\\\\?\\HID#VID_054C&PID_0DF2#wired-02", L"DualSense Edge", L"USB", devices::Picture::dualsense_edge, 100};
        usb_pad.bridge_id = L"bluetooth:112233445566"; usb_pad.charging = true; usb_pad.timing = {4, 4};
        receive({bt_pad, usb_pad});
        if (app.connected_pads_.size() != 2 ||
            devices::connectionBadge(app.connected_pads_[0]) != L"BT+" || app.connected_pads_[0].player_index != 1 ||
            devices::connectionBadge(app.connected_pads_[1]) != L"USB+" || app.connected_pads_[1].player_index != 2 ||
            app.connected_pads_[0].led_color != 0x0070D1u || app.connected_pads_[1].led_color != 0xE62E2Du) return 31189;
        if (!wait_usb(1)) return 31190; // Direct USB+ pad received its player 2 red LED + 2-dot player LEDs.

        // Show both pads in Settings → Kontrolery (TV + Desktop captures).
        app.screen_ = ScreenMode::settings;
        app.settings_state_.selectCategory(static_cast<int>(Category::gaming));
        app.buildSettingsRows();
        app.openSettingsPage(Page::controllers);
        const auto ds_page = std::find_if(app.settings_rows_.begin(), app.settings_rows_.end(),
                                          [](const Row& r) { return r.control == Control::page && r.page == Page::dualsense; });
        if (ds_page == app.settings_rows_.end() || ds_page->value != L"BT+ · DSX") return 31191;
        app.closeSettingsPage();
        app.settings_state_.options = true;
        app.settings_state_.selected[app.settings_state_.category] = rowIndex(Id::controller_pads);
        app.settings_state_.tile = 1; // Focus the USB+ DualSense Edge tile.
        app.ensureSettingVisible();
        const auto& pad_row = app.settings_rows_[rowIndex(Id::controller_pads)];
        if (pad_row.tiles.size() < 2 || pad_row.tiles[0].caption != L"BT+" || pad_row.tiles[0].action != tr(L"Opcje BT+") ||
            pad_row.tiles[1].caption != L"USB+" || pad_row.tiles[1].action != tr(L"Opcje USB+")) return 31192;
        if (!capture(L"dualsense-usb-bt-tiles.png")) return 31193;
        app.desktop_mode_ = true;
        if (!capture(L"dualsense-usb-bt-tiles-desktop.png")) return 31194;
        app.desktop_mode_ = false;

        // Open options modal for the USB+ pad, pick Green (swatch 3), verify persistence + USB HID 0x02 write.
        app.openDualSenseOptions(app.connected_pads_[1]);
        if (!app.dualsense_.setup.testing() || app.dualsense_.setup.pad_mode != dualsense_setup_ui::PadMode::usb_plus ||
            app.dualsense_.setup.buttons() != 16) return 31195;
        app.dualsense_.setup.focus = 15;
        app.dualSenseSetupAccept();
        PadReading sample{true, L"test", XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_LEFT_SHOULDER |
            XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_RIGHT_THUMB, 17500, -25100};
        sample.name = L"DualSense"; sample.l2 = 80; sample.r2 = 209; sample.rx = -8920; sample.ry = 15400;
        app.controller(sample);
        if (app.dualsense_.setup.reading.ry != 15400 || !capture(L"controller-test-tv.png")) return 23325;
        app.desktop_mode_ = true;
        if (!capture(L"controller-test-desktop.png")) return 23326;
        app.desktop_mode_ = false;
        app.dualsense_.setup.back_since = GetTickCount64() - 1500;
        app.controller(sample);
        if (app.dualsense_.setup.pad_mode != dualsense_setup_ui::PadMode::usb_plus) return 23327;
        const size_t usb_before = [&] { std::lock_guard lock(usb_mutex); return usb_writes.size(); }();
        app.dualsense_.setup.focus = 3; // Zielony (0x22C55E).
        app.dualSenseSetupAccept();
        if (app.settings_.dualsense_colors["112233445566"] != 0x22C55Eu || app.connected_pads_[1].led_color != 0x22C55Eu) return 31196;
        if (!wait_usb(usb_before + 1)) return 31197;
        {
            std::lock_guard lock(usb_mutex);
            const auto& rep = usb_writes.back().second;
            if (rep.size() != 48 || rep[0] != 0x02 || rep[45] != 0x22 || rep[46] != 0xC5 || rep[47] != 0x5E) return 31198;
        }
        if (!capture(L"dualsense-options-usb.png")) return 31199;
        app.desktop_mode_ = true;
        if (!capture(L"dualsense-options-usb-desktop.png")) return 31200;
        app.desktop_mode_ = false;
        app.dualSenseSetupClose();

        // Open options modal for the BT+ pad, pick Purple (swatch 4), verify bridge {"cmd":"led",...}.
        app.openDualSenseOptions(app.connected_pads_[0]);
        if (!app.dualsense_.setup.testing() || app.dualsense_.setup.pad_mode != dualsense_setup_ui::PadMode::bt_plus ||
            app.dualsense_.setup.buttons() != 19) return 31201;
        app.dualsense_.setup.focus = 4; // Fioletowy (0x9333EA).
        app.dualSenseSetupAccept();
        if (bridge->last().find(R"("cmd":"led")") == std::string::npos || bridge->last().find(R"("r":147)") == std::string::npos) return 31202;
        if (!capture(L"dualsense-options-bt.png")) return 31203;
        app.desktop_mode_ = true;
        if (!capture(L"dualsense-options-bt-desktop.png")) return 31204;
        app.desktop_mode_ = false;
        app.dualSenseSetupClose();

        // DSX UDP packet routing (ArtOfRallyDSX style): pad 0 (BT+) gets bridge {"cmd":"dsx",...}, pad 1 (USB+) gets 0x02 HID report.
        const size_t usb_before_dsx = [&] { std::lock_guard lock(usb_mutex); return usb_writes.size(); }();
        const auto dsx_pkt = dualsense_effects::parseDsxPacket(
            R"({"Instructions":[{"type":1,"parameters":[0,1,13,2,6]},{"type":2,"parameters":[0,255,32,0]},{"type":1,"parameters":[1,2,17,1,5,20]},{"type":2,"parameters":[1,0,255,128]}]})");
        app.onDualSenseDsxPacket(dsx_pkt);
        if (bridge->last().find(R"("cmd":"dsx")") == std::string::npos || bridge->last().find(R"("r":255)") == std::string::npos) return 31205;
        if (!wait_usb(usb_before_dsx + 1)) return 31206;
        {
            std::lock_guard lock(usb_mutex);
            const auto& rep = usb_writes.back().second;
            if (rep.size() != 48 || rep[0] != 0x02 || !(rep[1] & 0x04) || rep[11] != 0x26 || rep[46] != 255) return 31207;
        }
        // Game exit resets DSX overrides and restores user colours + neutral triggers.
        const size_t usb_before_reset = [&] { std::lock_guard lock(usb_mutex); return usb_writes.size(); }();
        app.resetDualSenseGameOverrides();
        if (!wait_usb(usb_before_reset + 1)) return 31208;
        {
            std::lock_guard lock(usb_mutex);
            const auto& rep = usb_writes.back().second;
            if (rep.size() != 48 || rep[11] != 0x05 || rep[45] != 0x22 || rep[46] != 0xC5 || rep[47] != 0x5E) return 31209;
        }

        // Toggle DSX UDP receiver off inside the DualSense subpage.
        app.settings_state_.open(Page::dualsense);
        app.buildSettingsRows();
        if (rowIndex(Id::dualsense_dsx_udp) < 0 || !app.settings_rows_[rowIndex(Id::dualsense_dsx_udp)].checked) return 31210;
        app.settingsToggle(app.settings_rows_[rowIndex(Id::dualsense_dsx_udp)]);
        if (app.settings_.dualsense_dsx_udp) return 31210;
        app.settings_.dualsense_dsx_udp = true;
        app.setDualSenseBridge(false);
        app.dualsense_.direct_output.reset();
        app.dualsense_.direct_writer = {};
    }

    app.dualsense_.backend.start = {};
    app.dualsense_.backend.reveal_leftovers = {};
    return 0;
}
