#pragma once
// The drawer's own pages: Zasilanie (battery, power mode, TDP, a game's own) and Sieć (Wi-Fi, Bluetooth), with their
// widgets. A made-up handheld answers in place of the system: nothing of this computer is read or switched.
#include "../src/ui/drawer_page.hpp"

int LauncherUiTest::drawerPages(HWND window) {
    namespace board = friends_layout::dashboard;
    using drawer_page::Id;
    using power_plan::Mode;
    struct Machine { // Changed from the workers, looked at between them.
        std::mutex lock;
        power_plan::Status power;
        radios::Status radio;
        std::vector<int> limits; // Every one that was set; 0: the firmware's own.
        std::vector<Mode> modes;
        bool refuse = false;
    };
    const auto machine = std::make_shared<Machine>();
    machine->power.battery = BatteryStatus{64, false};
    machine->power.watts = 14.3; machine->power.minutes = 130;
    machine->power.modes = {Mode::saver, Mode::balanced, Mode::performance};
    machine->power.mode = Mode::balanced;
    machine->power.limit = power_plan::Limit{7, 30, std::nullopt};
    machine->radio.wifi = {true, true, true, true};
    machine->radio.bluetooth = {true, true, true, true};
    machine->radio.signal = 82;

    Launcher app; app.hwnd_ = window;
    app.settings_.panel_combined = false; // Exercise the standalone drawer and its right-edge hit targets.
    std::vector<GameAction> opened;
    static std::vector<GameAction>* opened_here = nullptr;
    opened_here = &opened;
    app.execute_ = [](HWND, const GameAction& action) -> INT_PTR { opened_here->push_back(action); return 33; };
    app.power_read_ = [machine] { std::lock_guard hold(machine->lock); return machine->power; };
    app.radio_read_ = [machine] { std::lock_guard hold(machine->lock); return machine->radio; };
    app.power_mode_set_ = [machine](Mode mode) {
        std::lock_guard hold(machine->lock);
        if (machine->refuse) return false;
        machine->power.mode = mode; machine->modes.push_back(mode);
        return true;
    };
    app.power_limit_set_ = [machine](std::optional<int> watts) {
        std::lock_guard hold(machine->lock);
        if (machine->refuse) return false;
        machine->power.limit->watts = watts; machine->limits.push_back(watts.value_or(0));
        return true;
    };
    app.radio_set_ = [machine](radios::Kind kind, bool on) {
        std::lock_guard hold(machine->lock);
        auto& radio = kind == radios::Kind::wifi ? machine->radio.wifi : machine->radio.bluetooth;
        radio.on = on;
        if (kind == radios::Kind::wifi) machine->radio.signal = on ? std::optional<int>(82) : std::nullopt;
        return true;
    };
    if (!app.renderer_.initialize(window)) return 15900;
    const auto pump = [&] {
        MSG message{};
        while (PeekMessageW(&message, window, remote_message, remote_message, PM_REMOVE)) app.onRemote(std::unique_ptr<RemoteMessage>(reinterpret_cast<RemoteMessage*>(message.lParam)));
        while (PeekMessageW(&message, window, dashboard_message, dashboard_message, PM_REMOVE)) app.onDashboard(std::unique_ptr<DashboardMessage>(reinterpret_cast<DashboardMessage*>(message.lParam)));
    };
    const auto wait = [&](const std::function<bool()>& ready) {
        for (const auto until = GetTickCount64() + 5000; GetTickCount64() < until;) { pump(); if (ready()) return true; Sleep(5); }
        return false;
    };
    const auto capture = [&](const wchar_t* name) {
        wchar_t folder[4096]{};
        const auto count = GetEnvironmentVariableW(L"LAUNCHME_UI_CAPTURE_DIR", folder, 4096);
        app.notifications_.clear();
        app.friends_progress_ = app.friends_open_ ? 1.0f : 0.0f;
        return app.renderer_.captureForTest((count && count < 4096 ? std::filesystem::path(folder) : userConfigDirectory()) / name, [&] { app.paint(); });
    };
    const auto at = [&](Id id) {
        for (size_t i = 0; i < app.drawer_page_.rows.size(); ++i) if (app.drawer_page_.rows[i].id == id) return static_cast<int>(i);
        return -1;
    };
    const auto row = [&](Id id) -> const drawer_page::Row& { return app.drawer_page_.rows[static_cast<size_t>(at(id))]; };
    const auto focus = [&](Id id) { app.drawer_page_.focus = at(id); return at(id) >= 0; };
    const auto settle = [&] { app.power_limit_at_ = 1; app.tickEnergy(); }; // The slider has stood still long enough.
    const auto limits = [&] { std::lock_guard hold(machine->lock); return machine->limits; };
    const auto accept = [&] { app.enterDown(false); app.enterUp(); };

    auto library = std::make_unique<LibraryMessage>(); library->account = 1;
    const wchar_t* names[] = {L"Hades II", L"Hollow Knight: Silksong", L"Balatro", L"Portal 2"};
    for (uint32_t i = 0; i < 4; ++i) { Game game{7100 + i, names[i]}; game.last_played = 400 - i; library->games.push_back(std::move(game)); }
    app.onLibrary(std::move(library));
    app.showCategory(0);

    // Nothing known yet: no widgets for what the computer may not have.
    const auto offered = [&](const char* id) {
        const auto items = app.dashboardLayout().items;
        return std::any_of(items.begin(), items.end(), [&](const auto& item) { return item.id == id; });
    };
    if (offered("battery") || offered("network")) return 15901;
    app.tabDown(false); app.tabUp();
    if (!app.friendsOpen() || !wait([&] { return app.power_status_ && app.radio_status_; })) return 15902;
    if (!offered("battery") || !offered("network")) return 15903;
    if (!capture(L"drawer-widgets-power-network.png")) return 15904;
    {
        DrawerDashboard tile;
        app.energyTile(tile);
        if (tile.power_value != L"64%" || tile.power_caption != L"2 h 10 min" || tile.network_value != L"Wi-Fi" || tile.network_caption != L"mocny sygnał · Bluetooth") {
            if (i18n::language() == i18n::Language::pl) return 15905;
        }
    }

    // Zasilanie: opened by A on its widget, on the power mode; Right is the next mode, past the last one nothing.
    app.dashboard_tile_ = static_cast<int>(board::Tile::battery); app.dashboardEnsureVisible();
    if (!capture(L"drawer-widget-power-focused.png")) return 15906;
    accept();
    if (!app.drawerPageOpen() || app.dashboardShown() || !app.drawer_page_.focused() || app.drawer_page_.focused()->id != Id::mode) return 15907;
    if (at(Id::battery) != 0 || at(Id::limit) < 0 || at(Id::watts) >= 0 || at(Id::remember) >= 0 || at(Id::system) < 0) return 15908; // No game runs.
    if (!capture(L"drawer-power.png")) return 15909;
    app.navigate(1);
    if (app.power_status_->mode != Mode::performance || !wait([&] { std::lock_guard hold(machine->lock); return machine->modes == std::vector<Mode>{Mode::performance}; })) return 15910;
    app.navigate(1);
    if (app.power_status_->mode != Mode::performance) return 15911;
    // The own limit: on in the middle of the range, each step shown at once, the system asked once they end.
    app.friendsMove(1);
    if (app.drawer_page_.focused()->id != Id::limit) return 15912;
    accept();
    if (at(Id::watts) < 0 || row(Id::watts).value != 18 || !limits().empty()) return 15913;
    app.friendsMove(1);
    for (int i = 0; i < 4; ++i) app.navigate(-1);
    if (row(Id::watts).value != 14 || !limits().empty()) return 15914;
    settle();
    if (!wait([&] { return limits() == std::vector<int>{14}; }) || app.power_limit_own_ != 14) return 15915;
    if (!capture(L"drawer-power-limit.png")) return 15916;
    for (int i = 0; i < 40; ++i) app.navigate(-1);
    if (row(Id::watts).value != 7) return 15917; // Never under what the device takes.
    settle();
    if (!wait([&] { return limits() == std::vector<int>{14, 7}; })) return 15918;
    // The charger comes: the firmware forgets the limit, it is set again.
    {
        { std::lock_guard hold(machine->lock); machine->power.plugged = true; }
        auto status = *app.power_status_;
        status.plugged = true;
        app.energyRead(status, std::nullopt, app.energy_epoch_->load());
        if (!wait([&] { return limits() == std::vector<int>{14, 7, 7}; })) return 15919;
        // A reading begun before a change is no news.
        const auto old = app.energy_epoch_->load();
        app.powerMode(Mode::saver);
        status.mode = Mode::performance;
        app.energyRead(status, std::nullopt, old);
        if (app.power_status_->mode != Mode::saver) return 15920;
    }
    // The mouse: a click on a mode, a drag along the slider.
    const auto view = app.renderer_.viewport();
    const float left = view.width - friends_layout::drawer_width;
    const auto layout = [&] { return drawer_page::Layout{app.drawer_page_, left, view.height}; };
    {
        const auto pill = layout().option(at(Id::mode), 1);
        const float x = (pill.left + pill.right) * 0.5f * view.scale, y = (pill.top + pill.bottom) * 0.5f * view.scale;
        if (!app.hoverButton(x, y)) return 15921;
        app.click(x, y, false); app.pointerUp();
        if (app.power_status_->mode != Mode::balanced) return 15922;
        const auto track = layout().track(at(Id::watts));
        const float ty = (track.top + track.bottom) * 0.5f * view.scale;
        app.click((track.left + track.right) * 0.5f * view.scale, ty, false);
        if (!app.drawer_page_drag_ || std::abs(row(Id::watts).value - 18) > 1) return 15923;
        app.mouseMove((track.right + 200) * view.scale, ty);
        if (row(Id::watts).value != 30) return 15924;
        app.pointerUp();
        if (app.drawer_page_drag_) return 15925;
        app.mouseMove(track.left * view.scale, ty);
        if (row(Id::watts).value != 30) return 15926; // Let go: the pointer no longer moves it.
        settle();
        if (!wait([&] { return limits().back() == 30; })) return 15927;
    }
    // Refused by the system: said so, and the page shows what is really on.
    { std::lock_guard hold(machine->lock); machine->refuse = true; }
    app.notifications_.clear();
    app.powerMode(Mode::saver);
    if (!wait([&] { return !app.notifications_.empty() && app.power_status_->mode == Mode::balanced; })) return 15928;
    { std::lock_guard hold(machine->lock); machine->refuse = false; machine->limits.clear(); machine->modes.clear(); }

    // Tylko dla tej gry: what is on now goes with the game, and after it comes back what was before it.
    const Game game = app.public_library_.front();
    const auto key = gameKey(game);
    app.powerLimit(std::nullopt); app.powerMode(Mode::balanced);
    if (!wait([&] { return !app.power_status_->limit->watts && limits() == std::vector<int>{0}; })) return 15929;
    app.game_sessions_.try_emplace(key, GetTickCount64());
    app.drawerPageBuild();
    if (at(Id::remember) < 0 || row(Id::remember).text != game.name || row(Id::remember).on) return 15930;
    app.powerMode(Mode::saver);
    app.powerLimitChoose(10); settle();
    if (!wait([&] { return limits() == std::vector<int>{0, 10}; })) return 15931;
    if (!app.library_state_.game_power.empty()) return 15932; // Not asked for.
    focus(Id::remember); accept();
    if (app.library_state_.game_power[key] != LibraryState::GamePower{"saver", 10} || !row(Id::remember).on) return 15933;
    if (!capture(L"drawer-power-game.png")) return 15934;
    app.powerLimitChoose(12); settle(); // Changed again over the game: its own follows.
    if (app.library_state_.game_power[key].watts != 12 || !wait([&] { return limits().back() == 12; })) return 15935;
    { // Both providers are fakes. Only Apply dispatches, only successful choices are kept.
        std::vector<std::string> fans;
        std::vector<std::wstring> commands;
        app.cooling_.catalog = {"fancontrol", {"Gaming", "Desktop"}};
        app.cooling_.set = [&](const cooling::Choice& choice, const std::string&) {
            fans.push_back(choice.during);
            return cooling::Result{true, {}};
        };
        app.gpu_tool_ = {gpu_profiles::Kind::afterburner, L"MSIAfterburner.exe"};
        app.gpu_choices_ = gpu_profiles::fixedList(app.gpu_tool_.kind);
        app.launch_script_run_ = [&](std::wstring command, launch_scripts::Context) {
            commands.push_back(command);
            launch_scripts::Result result;
            result.started = result.finished = true; result.exit_code = 0;
            return result;
        };
        app.drawerPageBuild();
        if (at(Id::fan) != at(Id::watts) + 1 || !focus(Id::fan)) return 15960;
        accept();
        if (!focus(Id::fan_back)) return 15961;
        accept(); accept();
        if (!focus(Id::gpu)) return 15962;
        accept(); accept();
        if (!focus(Id::gpu_back)) return 15963;
        accept();
        if (!commands.empty() || !fans.empty() || !focus(Id::apply_profiles) || !row(Id::apply_profiles).enabled) return 15964;
        app.drawerPageBuild();
        if (!capture(L"drawer-cooling.png")) return 15965;
        app.settings_.panel_combined = true;
        if (app.panelSection() != side_panel::Section::power || !capture(L"panel-cooling.png")) return 15970;
        app.settings_.panel_combined = false;
        accept();
        if (!wait([&] { return !app.cooling_.busy; }) || fans != std::vector<std::string>{"Gaming"} ||
            commands.size() != 1 || commands.front().find(L"-Profile2") == std::wstring::npos) return 15966;
        if (app.library_state_.game_power.at(key).fan != cooling::Choice{"fancontrol", "Gaming", "Desktop"} ||
            app.library_state_.gpu_profiles.at(key) != LibraryState::GpuProfile{"2", "1"}) return 15967;
        app.coolingEnd(key);
        if (!wait([&] { return !app.cooling_.busy; }) || fans.back() != "Desktop") return 15968;
        app.coolingStart(key);
        app.coolingEnd(key); // Exit while the command is still queued.
        if (!wait([&] { return !app.cooling_.busy; }) || fans != std::vector<std::string>{"Gaming", "Desktop", "Gaming", "Desktop"}) return 15969;
        app.cooling_ = {};
        app.gpu_sessions_.clear(); app.gpu_tool_ = {}; app.gpu_choices_.clear();
        app.library_state_.gpu_profiles.clear();
        app.launch_script_run_ = {};
    }
    app.gamePowerEnded(key); app.game_sessions_.erase(key);
    if (!wait([&] { std::lock_guard hold(machine->lock); return machine->power.mode == Mode::balanced && !machine->power.limit->watts; })) return 15936;
    app.gamePowerStarted(key); app.game_sessions_.try_emplace(key, GetTickCount64()); // The next time it starts.
    if (!wait([&] { std::lock_guard hold(machine->lock); return machine->power.mode == Mode::saver && machine->power.limit->watts == 12; })) return 15937;
    app.gamePowerEnded(key); app.game_sessions_.erase(key);
    if (!wait([&] { std::lock_guard hold(machine->lock); return machine->power.mode == Mode::balanced && !machine->power.limit->watts; })) return 15938;
    app.library_state_.game_power.clear();

    { // A Mac: the battery and the Low Power Mode are only shown.
        const auto full = *app.power_status_;
        app.power_status_ = power_plan::Status{};
        app.power_status_->battery = BatteryStatus{91, true}; app.power_status_->plugged = true; app.power_status_->low_power = false;
        app.power_status_->watts = 27.5; app.power_status_->minutes = 40;
        app.drawerPageBuild(); app.drawer_page_.reset();
        if (app.drawer_page_.rows.size() != 3 || app.drawer_page_.focused()->id != Id::system || at(Id::note) != 2) return 15956;
        if (!capture(L"drawer-power-mac.png")) return 15957;
        app.power_status_ = full;
        app.drawerPageBuild();
    }

    // Back: the widgets, on the one it was opened from; Back again closes the drawer.
    app.back();
    if (app.drawerPageOpen() || !app.dashboardShown() || app.dashboard_tile_ != static_cast<int>(board::Tile::battery)) return 15939;
    // Sieć, with a pad on Bluetooth: switched off only by a second press, which moving away takes back.
    app.connected_pads_.clear();
    { devices::Controller pad; pad.id = L"pad"; pad.name = L"DualSense"; pad.bluetooth = true; app.connected_pads_.push_back(pad); }
    app.dashboardActivate(static_cast<int>(board::Tile::network));
    if (!app.drawerPageOpen() || !app.drawer_page_.focused() || app.drawer_page_.focused()->id != Id::wifi) return 15940;
    if (!capture(L"drawer-network.png")) return 15941;
    app.pad_input_ = true;
    focus(Id::bluetooth); app.drawerPageAccept();
    if (!app.radio_status_->bluetooth.on || app.drawer_page_asked_ != Id::bluetooth) return 15942;
    if (!capture(L"drawer-network-confirm.png")) return 15943;
    app.friendsMove(-1); app.friendsMove(1); app.drawerPageAccept();
    if (!app.radio_status_->bluetooth.on) return 15944;
    app.drawerPageAccept();
    if (app.radio_status_->bluetooth.on || !wait([&] { std::lock_guard hold(machine->lock); return !machine->radio.bluetooth.on; })) return 15945;
    if (at(Id::pair) >= 0) return 15946; // Nothing to pair with while it is off.
    app.drawerPageAccept(); // On again: never asked.
    if (!app.radio_status_->bluetooth.on || at(Id::pair) < 0) return 15947;
    focus(Id::wifi); app.drawerPageAccept(); // No download runs: at once.
    if (app.radio_status_->wifi.on || !wait([&] { std::lock_guard hold(machine->lock); return !machine->radio.wifi.on; })) return 15948;
    if (!capture(L"drawer-network-off.png")) return 15949;
    focus(Id::system); app.drawerPageAccept();
    if (opened.empty() || opened.back().target != L"ms-settings:network-wifi" || app.friendsOpen()) return 15950;
    // A child's profile: everything is shown, nothing can be changed.
    app.tabDown(false); app.tabUp();
    if (app.drawerPageOpen()) return 15951; // The drawer opens on its widgets.
    {
        ::profiles::Profile child;
        child.id = "drawer-child"; child.name = L"Ola"; child.kind = ::profiles::Kind::child;
        app.profiles_.store.people.push_back(child);
        const auto before = std::exchange(app.profiles_.current, child.id);
        app.cooling_.catalog = {"fancontrol", {"Gaming"}};
        app.dashboardActivate(static_cast<int>(board::Tile::battery));
        if (at(Id::fan) >= 0 || at(Id::apply_profiles) >= 0) return 15971;
        if (!app.drawerPageOpen() || app.drawer_page_.focus != -1 || row(Id::mode).enabled || at(Id::system) >= 0) return 15952;
        app.friendsMove(1);
        if (app.drawer_page_.focus != -1) return 15953; // Nothing to step on.
        if (!capture(L"drawer-power-child.png")) return 15954;
        app.friendsAccept(); // Back, where the focus is.
        if (app.drawerPageOpen()) return 15955;
        app.profiles_.current = before;
        app.profiles_.store.people.pop_back();
    }
    app.closeFriends();
    pump();
    return 0;
}
