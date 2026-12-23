// Obsługa DualSense przez Bluetooth (src/platform/dualsense_bridge.hpp): the switches in Ustawienia → Kontrolery →
// Zaawansowane, the offer shown when a DualSense or DualSense Edge connects over Bluetooth, and the one-time
// setup's dialog (Tryb TV: dualsense_setup_renderer.cpp, the desktop window: desktop_dialogs_renderer.cpp).
#include "launcher.hpp"
#include "../platform/atomic_file.hpp"
#include "../dualsense_bridge/dualsense_effects.hpp"
#include "../dualsense_bridge/feature_test.hpp"
#include "../model/controller_models.hpp"
#include "../model/bridged_controllers.hpp"

#include <algorithm>

namespace {
#ifdef _WIN32
constexpr bool dualsense_windows = true;
#else
constexpr bool dualsense_windows = false;
#endif

DualSenseOutput& ensureDirectOutput(DualSenseBtState& state) {
    if (!state.direct_output) {
        if (state.direct_writer) {
            state.direct_output = std::make_unique<DualSenseOutput>(state.direct_writer);
        } else {
#ifdef LAUNCHME_UI_TEST
            state.direct_output = std::make_unique<DualSenseOutput>(
                [](const std::wstring&, std::span<const uint8_t>) { return true; });
#else
            state.direct_output = std::make_unique<DualSenseOutput>();
#endif
        }
    }
    return *state.direct_output;
}

std::string bridgeMacForPad(const DualSenseBtState& state, const devices::Controller& pad) {
    for (const auto& mac : state.attached) {
        const auto id = devices::bridgeControllerId(mac);
        if (!id.empty() && (id == pad.bluetooth_id || id == pad.bridge_id)) return mac;
    }
    return {};
}
} // namespace

void Launcher::readDualSenseStatus() {
    if (dualsense_.status_reading) return;
    dualsense_.status_reading = true;
    const auto generation = ++dualsense_.status_generation;
    runOnWorker([status = dualsense_.backend.status] { return status ? status() : dualsense_bridge::Status{}; },
        [generation](Launcher& app, std::optional<dualsense_bridge::Status> status) {
            auto& state = app.dualsense_;
            if (generation != state.status_generation) return;
            state.status_reading = false;
            state.status = status.value_or(dualsense_bridge::Status{});
            if (state.setup.open && !state.setup.testing() && !state.setup.started) {
                state.setup.checking = false;
                state.setup.progress = dualsense_bridge::plan(*state.status, dualsense_windows);
            }
            app.syncDualSenseBridge();
            if (app.settingsOpen()) app.buildSettingsRows();
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        });
}

// A DualSense newly connected over Bluetooth while the bridge is off: the offer waits for a quiet moment.
void Launcher::dualSenseControllers(const std::vector<devices::Controller>& pads) {
    std::set<std::wstring> now;
    bool arrived = false;
    for (const auto& pad : pads) {
        if (!devices::bluetoothDualSense(pad)) continue;
        now.insert(pad.id);
        if (!dualsense_.bluetooth_pads.contains(pad.id)) arrived = true;
    }
    dualsense_.bluetooth_pads = std::move(now);
    syncDualSenseColors();
    if (!arrived || settings_.dualsense_bt_bridge || settings_.dualsense_bt_prompt_dismissed || dualsense_.offer_shown) return;
    dualsense_.offer_pending = true;
    if (!dualsense_.status) readDualSenseStatus();
    showDualSenseOffer();
}

void Launcher::dualSenseOfferAnswer(int index) {
    // 0 install (or switch on, when the drivers are there), 1 later, 2 never ask again.
    if (index == 2) {
        settings_.dualsense_bt_prompt_dismissed = true;
        settingsChanged();
        return;
    }
    if (index != 0) return;
    if (dualsense_.status && dualsense_.status->ready()) { setDualSenseBridge(true); return; }
    openDualSenseSetup(true);
}

void Launcher::openDualSenseOptions(const devices::Controller& pad) {
    using PadMode = dualsense_setup_ui::PadMode;
    auto& ui = dualsense_.setup;
    if (ui.open) return;
    const auto badge = devices::connectionBadge(pad);
    PadMode mode = PadMode::bt;
    std::string bridge_mac;
    if (badge == L"BT+") {
        bridge_mac = bridgeMacForPad(dualsense_, pad);
        if (!dualsense_.client || bridge_mac.empty()) {
            showNotification(NotificationKind::controller, L"DualSense", tr(L"Brak połączenia z mostkiem BT+."));
            return;
        }
        mode = PadMode::bt_plus;
    } else if (badge == L"USB+") {
        mode = PadMode::usb_plus;
    }
    ui = {};
    ui.open = true;
    ui.checking = false;
    ui.pad_mode = mode;
    ui.test_mac = bridge_mac;
    ui.pad_color_key = devices::padColorKey(pad);
    ui.pad_hid_path = pad.id;
    ui.disconnect_id = pad.bluetooth_id;
    ui.player_index = pad.player_index > 0 ? pad.player_index : 1;
    const auto found = settings_.dualsense_colors.find(ui.pad_color_key);
    ui.selected_color = found != settings_.dualsense_colors.end() ? found->second : dualsense_effects::color_auto;
    ui.focus = 0;
    for (int i = 0; i < dualsense_setup_ui::TestLayout::swatches; ++i) {
        if (dualsense_effects::color_presets[static_cast<size_t>(i)].value == ui.selected_color) {
            ui.focus = i;
            break;
        }
    }
    audio_.drawer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openDualSenseTests(const std::wstring& target) {
    if (dualsense_.setup.open) return;
    const auto findIn = [&](const std::vector<devices::Controller>& pads) -> const devices::Controller* {
        for (const auto& pad : pads) {
            if (!pad.connected || !devices::dualSenseFamily(pad.picture)) continue;
            if (!target.empty() && (pad.id == target || pad.bluetooth_id == target || pad.bridge_id == target)) return &pad;
        }
        return nullptr;
    };
    if (const auto* pad = findIn(settings_devices_.controllers)) { openDualSenseOptions(*pad); return; }
    if (const auto* pad = findIn(connected_pads_)) { openDualSenseOptions(*pad); return; }
    if (dualsense_.client && !target.empty()) {
        for (const auto& mac : dualsense_.attached) {
            if (devices::bridgeControllerId(mac) != target) continue;
            devices::Controller pad;
            pad.id = target;
            pad.bluetooth_id = target;
            pad.connection = L"BT+";
            pad.usbip = true;
            pad.picture = devices::Picture::dualsense;
            pad.player_index = 1;
            openDualSenseOptions(pad);
            return;
        }
    }
    showNotification(NotificationKind::controller, L"DualSense", tr(L"Brak połączenia z mostkiem BT+."));
}

void Launcher::selectDualSenseColor(uint32_t color) {
    auto& ui = dualsense_.setup;
    if (!ui.testing() || ui.pad_color_key.empty()) return;
    ui.selected_color = color;
    if (color == dualsense_effects::color_auto) settings_.dualsense_colors.erase(ui.pad_color_key);
    else settings_.dualsense_colors[ui.pad_color_key] = color;
    settingsChanged();
    devices::assignDualSenseVisuals(connected_pads_, settings_.dualsense_colors, dualsense_.game_light);
    devices::assignDualSenseVisuals(settings_devices_.controllers, settings_.dualsense_colors);
    devices::assignDualSenseVisuals(device_state_.data.controllers, settings_.dualsense_colors);
    // Clear any temporary DSX lightbar override so the player sees the picked colour right away.
    if (auto it = dualsense_.overlays.find(ui.pad_color_key); it != dualsense_.overlays.end())
        it->second.dsx_led = false;
    syncDualSenseColors();
    // Direct feedback when the pad was opened from a synthetic/panel list not yet in connected_pads_.
    if (ui.pad_mode != dualsense_setup_ui::PadMode::bt_plus && !ui.pad_hid_path.empty()) {
        const uint32_t rgb = dualsense_effects::resolveColor(color, ui.player_index);
        dualsense_effects::PadOutputState out;
        out.set_led = true;
        out.led_r = static_cast<uint8_t>((rgb >> 16) & 0xffu);
        out.led_g = static_cast<uint8_t>((rgb >> 8) & 0xffu);
        out.led_b = static_cast<uint8_t>(rgb & 0xffu);
        out.set_player_leds = true;
        out.player_leds = dualsense_effects::playerLedMask(ui.player_index);
        ensureDirectOutput(dualsense_).send(ui.pad_hid_path, ui.pad_mode == dualsense_setup_ui::PadMode::bt, out);
    }
    audio_.navigate();
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::sendDualSenseTest(int effect) {
    using PadMode = dualsense_setup_ui::PadMode;
    auto& ui = dualsense_.setup;
    if (!ui.testing()) return;
    if (ui.pad_mode == PadMode::bt_plus) {
        if (dualsense_.test_serial == 2147483647) dualsense_.test_serial = 0;
        ui.serial = ++dualsense_.test_serial;
        // The address is the exact bridge spelling, validated by bridgeControllerId on entry.
        const std::string command = "{\"cmd\":\"test\",\"mac\":\"" + ui.test_mac +
            "\",\"serial\":" + std::to_string(ui.serial) + ",\"effect\":" + std::to_string(effect) + "}";
        if (!dualsense_.client || !dualsense_.client->send(command)) {
            showNotification(NotificationKind::controller, L"DualSense", tr(L"Brak połączenia z mostkiem BT+."));
            effect = 0;
        }
    } else {
        dualsense_effects::PadOutputState out;
        const bool stop = effect == pad_test::stop;
        if (stop || effect == pad_test::sweep) {
            out.set_rumble = true;
            out.rumble_left = stop ? 0 : 140;
            out.rumble_right = stop ? 0 : 200;
        }
        if (stop || effect >= pad_test::resistance) {
            const auto block = pad_test::trigger(effect);
            out.set_left_trigger = out.set_right_trigger = true;
            out.left_trigger = out.right_trigger = block;
        }
        const uint32_t rgb = dualsense_effects::resolveColor(ui.selected_color, ui.player_index);
        out.set_led = true;
        out.led_r = static_cast<uint8_t>((rgb >> 16) & 0xffu);
        out.led_g = static_cast<uint8_t>((rgb >> 8) & 0xffu);
        out.led_b = static_cast<uint8_t>(rgb & 0xffu);
        out.set_player_leds = true;
        out.player_leds = dualsense_effects::playerLedMask(ui.player_index);
        ensureDirectOutput(dualsense_).send(ui.pad_hid_path, ui.pad_mode == PadMode::bt, out);
        ui.direct_test_until = stop ? 0 : GetTickCount64() + static_cast<uint64_t>(pad_test::duration(effect));
    }
    ui.level = ui.left = ui.right = 0;
    ui.effect = effect;
    ui.remaining = pad_test::duration(effect);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::tickDualSenseDirectTest(const PadReading* reading) {
    auto& ui = dualsense_.setup;
    if (!ui.testing() || ui.pad_mode == dualsense_setup_ui::PadMode::bt_plus || !ui.effect) return;
    const auto now = GetTickCount64();
    if (ui.direct_test_until && now >= ui.direct_test_until) {
        sendDualSenseTest(pad_test::stop);
        return;
    }
    const int rem = ui.direct_test_until > now ? static_cast<int>(ui.direct_test_until - now) : 0;
    bool dirty = (rem / 250) != (ui.remaining / 250);
    ui.remaining = rem;
    if (reading && reading->connected && ui.effect >= pad_test::resistance) {
        if (ui.left != reading->l2 || ui.right != reading->r2) {
            ui.left = reading->l2;
            ui.right = reading->r2;
            dirty = true;
        }
    }
    if (dirty) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openDualSenseSetup(bool enable_after) {
    auto& state = dualsense_;
    if (state.setup.open) return;
    state.setup = {};
    state.setup.open = true;
    state.enable_after_setup = enable_after;
    if (state.status) {
        state.setup.checking = false;
        state.setup.progress = dualsense_bridge::plan(*state.status, dualsense_windows);
    } else state.setup.progress = dualsense_bridge::plan({}, dualsense_windows);
    if (!enable_after && state.status && state.status->installed() && state.status->reboot_pending) {
        state.setup.started = true;
        state.setup.progress.outcome = dualsense_bridge::Outcome::reboot;
        state.setup.progress.find(dualsense_bridge::StepKind::start)->state = dualsense_bridge::StepState::skipped;
        state.setup.focus = 1;
    }
    state.status.reset(); // Read again: drivers may have come or gone since.
    state.status_reading = false;
    readDualSenseStatus();
    audio_.drawer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::startDualSenseSetup() {
    auto& state = dualsense_;
    state.setup.started = true;
    state.setup.cancelling = false;
    state.setup.focus = 0;
    state.setup.progress.outcome = dualsense_bridge::Outcome::running;
    state.cancel = std::make_shared<std::atomic_bool>(false);
    const auto generation = ++state.setup_generation;
    const auto post = uiPost();
    const auto deliver = [post, generation](const dualsense_bridge::Progress& progress) {
        post([generation, progress](Launcher& app) { app.onDualSenseProgress(generation, progress); });
    };
    if (!work_.start([install = state.backend.install, cancel = state.cancel, deliver] {
            if (!install) {
                dualsense_bridge::Progress progress; progress.outcome = dualsense_bridge::Outcome::failed;
                deliver(progress);
                return;
            }
            deliver(install(deliver, *cancel));
        })) {
        state.setup.progress.outcome = dualsense_bridge::Outcome::failed;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::onDualSenseProgress(uint64_t generation, dualsense_bridge::Progress progress) {
    auto& state = dualsense_;
    if (generation != state.setup_generation || !state.setup.started || state.setup.progress.terminal()) return;
    const bool finished = progress.outcome == dualsense_bridge::Outcome::finished && !state.setup.progress.terminal();
    state.setup.progress = std::move(progress);
    if (state.setup.progress.terminal()) {
        state.setup.cancelling = false;
        state.setup.focus = state.setup.progress.outcome == dualsense_bridge::Outcome::reboot ? 1 : 0;
        state.status.reset(); state.status_reading = false;
        readDualSenseStatus();
        if (state.setup.progress.outcome == dualsense_bridge::Outcome::cancelled) { state.setup.open = false; audio_.back(); }
    }
    if (finished && state.enable_after_setup) setDualSenseBridge(true);
    // A driver that needs Windows restarted: the switch stays on and the bridge starts after the restart.
    if (state.setup.progress.outcome == dualsense_bridge::Outcome::reboot && state.enable_after_setup && !settings_.dualsense_bt_bridge) {
        settings_.dualsense_bt_bridge = true;
        settingsChanged();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::dualSenseSetupKey(WPARAM key, bool repeated) {
    auto& ui = dualsense_.setup;
    if (!ui.open) return;
    if (key == VK_ESCAPE || key == VK_BACK) { dualSenseSetupClose(); return; }
    if (key == VK_F11 && !repeated) { toggleFullscreen(); return; }
    if (ui.pad_mode == dualsense_setup_ui::PadMode::monitor) {
        if (key == VK_RETURN && !repeated) dualSenseSetupClose();
        return;
    }
    if (ui.testing()) {
        const int sw = dualsense_setup_ui::TestLayout::swatches;
        const int tc = ui.testCount(), fc = ui.footerCount();
        if (key == VK_LEFT) {
            if (ui.focus < sw) { if (ui.focus > 0) --ui.focus; }
            else if (ui.focus < sw + tc) { if ((ui.focus - sw) % 2 == 1) --ui.focus; }
            else if (ui.focus > sw + tc) --ui.focus;
        }
        if (key == VK_RIGHT) {
            if (ui.focus < sw) { if (ui.focus + 1 < sw) ++ui.focus; }
            else if (ui.focus < sw + tc) { if ((ui.focus - sw) % 2 == 0 && ui.focus + 1 < sw + tc) ++ui.focus; }
            else if (ui.focus < sw + tc + fc) ++ui.focus;
        }
        if (key == VK_DOWN) {
            if (ui.focus < sw) ui.focus = sw + (ui.focus >= sw / 2 ? 1 : 0);
            else if (ui.focus + 2 < sw + tc) ui.focus += 2;
            else if (ui.focus < sw + tc) ui.focus = sw + tc + (fc == 2 && (ui.focus - sw) % 2 == 1 ? 1 : 0);
        }
        if (key == VK_UP) {
            if (ui.focus >= sw + tc) {
                const int col = std::min(1, ui.focus - (sw + tc));
                ui.focus = sw + tc - 2 + col;
            } else if (ui.focus >= sw + 2) ui.focus -= 2;
            else if (ui.focus >= sw) ui.focus = ui.focus == sw ? 2 : 7;
        }
    } else {
        if (key == VK_LEFT || key == VK_UP) ui.focus = ui.buttons() > 1 ? 1 : 0;
        if (key == VK_RIGHT || key == VK_DOWN) ui.focus = 0;
    }
    if (key == VK_TAB) ui.focus = (ui.focus + 1) % ui.buttons();
    if ((key == VK_RETURN || key == VK_SPACE) && !repeated) { dualSenseSetupAccept(); return; }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::dualSenseSetupAccept() {
    using dualsense_bridge::Outcome;
    auto& ui = dualsense_.setup;
    if (!ui.open) return;
    if (ui.focus < 0 || ui.focus >= ui.buttons()) ui.focus = 0;
    if (ui.pad_mode == dualsense_setup_ui::PadMode::monitor) { dualSenseSetupClose(); return; }
    if (ui.testing() && ui.focus == ui.buttons() - 1) { openPadMonitor(); return; }
    if (ui.testing()) {
        const int sw = dualsense_setup_ui::TestLayout::swatches;
        const int tc = ui.testCount(), fc = ui.footerCount();
        if (ui.focus < sw) {
            selectDualSenseColor(dualsense_effects::color_presets[static_cast<size_t>(ui.focus)].value);
            return;
        }
        const int b = ui.focus - sw;
        if (b < tc) {
            static constexpr int direct_effects[] = {pad_test::sweep, pad_test::resistance, pad_test::breakaway, pad_test::vibration};
            const int effect = ui.pad_mode == dualsense_setup_ui::PadMode::bt_plus ? (b + 1) : direct_effects[b];
            sendDualSenseTest(ui.effect == effect ? pad_test::stop : effect);
        } else {
            const auto target = !ui.disconnect_id.empty() ? ui.disconnect_id : devices::bridgeControllerId(ui.test_mac);
            const bool disconnect = fc == 2 && (b - tc) == 0;
            dualSenseSetupClose();
            if (disconnect && device_service_ && !target.empty()) {
                device_service_->submit({devices::Action::disconnect, target});
                next_panel_poll_ = settings_device_poll_ = 0;
            }
        }
        return;
    }
    if (!ui.started) {
        if (ui.focus == 1) { dualSenseSetupClose(); return; }
        if (!ui.primaryEnabled()) return;
        audio_.navigate();
        startDualSenseSetup();
        return;
    }
    switch (ui.progress.outcome) {
    case Outcome::running: dualSenseSetupClose(); return; // Anuluj.
    case Outcome::reboot:
        if (ui.focus == 0) {
            ui.open = false;
            power_(PowerAction::restart);
        } else dualSenseSetupClose();
        break;
    case Outcome::failed:
        if (ui.focus == 0) {
            // Spróbuj ponownie: from a fresh status, the steps already done stay done.
            const bool enable = dualsense_.enable_after_setup;
            ui.open = false;
            openDualSenseSetup(enable);
            return;
        }
        dualSenseSetupClose();
        return;
    default: dualSenseSetupClose(); return;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::dualSenseSetupClose() {
    auto& ui = dualsense_.setup;
    if (ui.pad_mode == dualsense_setup_ui::PadMode::monitor && ui.return_mode != dualsense_setup_ui::PadMode::none) {
        ui.pad_mode = ui.return_mode;
        ui.return_mode = dualsense_setup_ui::PadMode::none;
        ui.focus = ui.saved_focus;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (ui.testing() && ui.effect) sendDualSenseTest(pad_test::stop);
    if (ui.started && !ui.progress.terminal()) {
        // An installer already running finishes on its own; the steps after it do not start.
        if (dualsense_.cancel) dualsense_.cancel->store(true);
        ui.cancelling = true;
    } else {
        ui.open = false;
        audio_.back();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::setDualSenseBridge(bool on) {
    if (settings_.dualsense_bt_bridge == on) return;
    settings_.dualsense_bt_bridge = on;
    settingsChanged();
    dualsense_.restarts = 0;
    dualsense_.bridge_error.clear();
    if (on) showNotification(NotificationKind::controller, tr(L"DualSense przez Bluetooth"), tr(L"Obsługa włączona"));
    syncDualSenseBridge();
}

// Id::dualsense_bt: on when the system has everything, else the setup first; off at once.
void Launcher::toggleDualSenseBridge() {
    if (settings_.dualsense_bt_bridge) { setDualSenseBridge(false); return; }
    if (dualsense_.status && !dualsense_.status->supported) {
        // Nothing to install here: say why instead of a setup that cannot finish.
        showNotification(NotificationKind::controller, tr(L"DualSense przez Bluetooth"), tr(dualsense_.status->detail));
        return;
    }
    if (dualsense_.status && dualsense_.status->ready()) { setDualSenseBridge(true); return; }
    if (dualsense_.status && dualsense_.status->installed() && dualsense_.status->reboot_pending) {
        // Drivers in place, Windows not restarted yet: it turns on, the bridge starts after the restart.
        setDualSenseBridge(true);
        return;
    }
    openDualSenseSetup(true);
}

void Launcher::toggleDualSenseSpeaker() {
    settings_.dualsense_bt_speaker = !settings_.dualsense_bt_speaker;
    settingsChanged();
    sendDualSenseConfigure(); // Live: the bridge switches the pad's speaker without reconnecting it.
}

// Opcje uruchamiania's "Pełna obsługa DualSense po BT": offered while the bridge is on and can run.
bool Launcher::dualSenseBridgeOffered() const {
    return settings_.dualsense_bt_bridge && dualsense_.status && dualsense_.status->installed();
}

// A running game turned the bridge off for itself (launch_flags.cpp).
bool Launcher::dualSensePausedForGame() const {
    return std::any_of(launch_runs_.begin(), launch_runs_.end(), [](const auto& run) { return run.second.dualsense_paused; });
}

// The switch's second line: what it does, then where things stand.
std::wstring Launcher::dualSenseRowDescription() const {
    std::wstring text = tr(L"Pełna haptyka i adaptacyjne triggery bez kabla (wirtualny DualSense USB).");
    const auto& status = dualsense_.status;
    if (!status) return text;
    std::wstring state;
    if (!status->supported) state = tr(L"Niedostępne w tym systemie");
    else if (!status->installed()) state = tr(L"Wymaga instalacji sterowników");
    else if (status->reboot_pending) state = tr(L"Wymaga restartu komputera");
    else if (!status->bridge) state = tr(L"Brak programu mostka");
    else if (settings_.dualsense_bt_bridge && dualSensePausedForGame()) state = tr(L"Wyłączone na czas gry");
    else if (settings_.dualsense_bt_bridge && !dualsense_.bridge_error.empty()) state = tr(dualsense_.bridge_error);
    else if (settings_.dualsense_bt_bridge && !dualsense_.attached.empty()) state = tr(L"Działa jako pad USB");
    else if (settings_.dualsense_bt_bridge) state = tr(L"Aktywne");
    return state.empty() ? text : text + L" · " + state;
}

// The bridge runs while the switch is on and the system has every part (and Windows has restarted since a
// driver came); it is closed as soon as either stops being true.
void Launcher::syncDualSenseBridge() {
    auto& state = dualsense_;
    const bool wanted = settings_.dualsense_bt_bridge && state.status && state.status->ready() && !closing_ && state.backend.start &&
                        !dualSensePausedForGame();
    if (!wanted) {
        if (state.client || state.client_starting) stopDualSenseBridge();
        // Off, with the parts in place: once a session, pads a crashed run left hidden are given back.
        if (!state.leftovers_checked && state.status && state.status->installed() && state.backend.reveal_leftovers) {
            state.leftovers_checked = true;
            work_.start([reveal = state.backend.reveal_leftovers] { reveal(); });
        }
        return;
    }
    if (state.client || state.client_starting || (state.restarts > 3 && GetTickCount64() < state.restart_window)) return;
    state.bridge_error.clear();
    state.client_starting = true;
    const auto generation = ++state.client_generation;
    const auto post = uiPost();
    if (!work_.start([start = state.backend.start, post, generation] {
            auto on_line = [post, generation](std::string line) {
                post([generation, line = std::move(line)](Launcher& app) { app.onDualSenseBridgeLine(generation, line); });
            };
            auto on_exit = [post, generation] { post([generation](Launcher& app) { app.onDualSenseBridgeExit(generation); }); };
            std::wstring error;
            auto client = std::make_shared<std::unique_ptr<dualsense_bridge::Client>>(start(on_line, on_exit, error));
            // Delivered through a shared holder: a launcher already gone frees the client here, ending the session.
            post([generation, client, error](Launcher& app) { app.onDualSenseBridgeStarted(generation, client, error); });
        }))
        state.client_starting = false;
}

void Launcher::onDualSenseBridgeStarted(uint64_t generation, std::shared_ptr<std::unique_ptr<dualsense_bridge::Client>> client,
                                        std::wstring error) {
    auto& state = dualsense_;
    if (generation != state.client_generation) return; // Switched off meanwhile: the holder closes it.
    state.client_starting = false;
    if (!*client) {
        state.bridge_error = error.empty() ? std::wstring(L"Nie można uruchomić usługi mostka.") : error;
        if (settingsOpen()) buildSettingsRows();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    state.client = std::move(*client);
    sendDualSenseConfigure();
}

void Launcher::onDualSenseBridgeLine(uint64_t generation, const std::string& line) {
    using dualsense_bridge::EventKind;
    auto& state = dualsense_;
    if (generation != state.client_generation || (!state.client && !state.client_starting)) return;
    const auto event = dualsense_bridge::parseEvent(line);
    switch (event.kind) {
    case EventKind::test_status: {
        auto& ui = state.setup;
        if (!ui.testing() || ui.pad_mode == dualsense_setup_ui::PadMode::monitor || ui.test_mac != event.mac || ui.serial != event.serial) return;
        ui.effect = event.effect;
        ui.remaining = event.remaining;
        ui.level = event.level;
        ui.left = event.left;
        ui.right = event.right;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    case EventKind::ready: sendDualSenseConfigure(); break;
    case EventKind::pad_attached:
        state.attached.insert(event.mac);
        // Raw Input arrival may have delivered the census before the pipe event.
        devices::mergeBridgedControllers(connected_pads_, state.attached);
        devices::assignDualSenseVisuals(connected_pads_, settings_.dualsense_colors, dualsense_.game_light);
        onControllerCount(connected_pads_.size());
        state.bridge_error.clear();
        state.quiet_until = GetTickCount64() + 8000; // The Bluetooth pad goes, its USB twin comes.
        // Force pushing the user's LED colour & player indicators onto the newly attached BT+ pad.
        state.last_synced_led.erase(dualsense_effects::normalizeMacKey(event.mac));
        syncDualSenseColors();
        break;
    case EventKind::pad_detached:
        if (state.setup.testing() && state.setup.test_mac == event.mac) state.setup = {};
        state.attached.erase(event.mac);
        state.last_synced_led.erase(dualsense_effects::normalizeMacKey(event.mac));
        break; // Turned off or out of range: a real disconnect.
    case EventKind::error:
        if (event.code == "driver_missing" || event.code == "hidhide_missing" || event.code == "reboot_required") {
            state.bridge_error = L"Wymaga instalacji sterowników";
            state.status.reset(); state.status_reading = false;
            readDualSenseStatus();
        } else if (!event.detail.empty()) {
            state.bridge_error = L"Nie udało się połączyć pada";
        }
        break;
    case EventKind::unknown: break;
    }
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::onDualSenseBridgeExit(uint64_t generation) {
    auto& state = dualsense_;
    if (generation != state.client_generation || (!state.client && !state.client_starting)) return;
    // A fast exit can reach the UI before the worker hands over the client. Invalidate that handover too.
    state.client_starting = false;
    // The bridge went away by itself (crashed, or its service was stopped): Windows reveals nothing for us, the
    // bridge's next start does. Retried three times a minute, then left until the switch is flipped again.
    state.client.reset();
    if (state.setup.testing() && state.setup.pad_mode != dualsense_setup_ui::PadMode::monitor) state.setup = {};
    state.attached.clear();
    ++state.client_generation;
    const auto now = GetTickCount64();
    if (now > state.restart_window) { state.restart_window = now + 60000; state.restarts = 0; }
    if (++state.restarts <= 3) syncDualSenseBridge();
    else state.bridge_error = L"Mostek przestał działać";
    if (settingsOpen()) buildSettingsRows();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::stopDualSenseBridge() {
    auto& state = dualsense_;
    ++state.client_generation; // A start still on its worker ends its own client when it arrives.
    state.client_starting = false;
    if (state.client) {
        if (!state.attached.empty()) state.quiet_until = GetTickCount64() + 8000; // USB twins go, Bluetooth pads come back.
        state.client.reset(); // Sends shutdown and closes: the bridge reveals the pads and detaches its own.
    }
    if (state.setup.testing() && state.setup.pad_mode != dualsense_setup_ui::PadMode::monitor) state.setup = {};
    state.attached.clear();
}

void Launcher::sendDualSenseConfigure() {
    if (!dualsense_.client) return;
    dualsense_bridge::Settings settings;
    settings.speaker = settings_.dualsense_bt_speaker;
    settings.mic = settings_.dualsense_bt_mic;
    settings.haptics_gain = settings_.dualsense_bt_haptics;
    dualsense_.client->send(dualsense_bridge::configureCommand(settings));
}

bool Launcher::dualSenseToastQuiet(const devices::Controller& pad) const {
    return (pad.picture == devices::Picture::dualsense || pad.picture == devices::Picture::dualsense_edge) &&
           GetTickCount64() < dualsense_.quiet_until;
}

void Launcher::syncDualSenseColors(bool reset_game) {
    devices::assignDualSenseVisuals(connected_pads_, settings_.dualsense_colors, dualsense_.game_light);
    std::set<std::string> present_keys;
    int ds_count = 0, first_battery = 100;
    for (const auto& pad : connected_pads_) {
        if (!pad.connected || !devices::dualSenseFamily(pad.picture)) continue;
        if (ds_count == 0 && pad.battery) first_battery = *pad.battery;
        ++ds_count;
        const auto key = devices::padColorKey(pad);
        if (key.empty()) continue;
        present_keys.insert(key);
        const auto it = settings_.dualsense_colors.find(key);
        const uint32_t configured = it != settings_.dualsense_colors.end() ? it->second : dualsense_effects::color_auto;
        const uint32_t rgb = dualsense_effects::resolveColor(configured, pad.player_index, dualsense_.game_light);
        const uint8_t r = static_cast<uint8_t>((rgb >> 16) & 0xffu);
        const uint8_t g = static_cast<uint8_t>((rgb >> 8) & 0xffu);
        const uint8_t b = static_cast<uint8_t>(rgb & 0xffu);
        const uint8_t player_leds = dualsense_effects::playerLedMask(pad.player_index);
        auto& overlay = dualsense_.overlays[key];
        overlay.has_user_led = true;
        overlay.user_r = r; overlay.user_g = g; overlay.user_b = b;
        overlay.has_user_player_leds = true;
        overlay.user_player_leds = player_leds;

        const std::pair<uint32_t, int> sig{rgb | (configured == dualsense_effects::color_off ? 0x01000000u : 0u), pad.player_index};
        const auto prev = dualsense_.last_synced_led.find(key);
        if (!reset_game && prev != dualsense_.last_synced_led.end() && prev->second == sig) continue;
        dualsense_.last_synced_led[key] = sig;

        const auto bridge_mac = bridgeMacForPad(dualsense_, pad);
        if (!bridge_mac.empty() && dualsense_.client) {
            dualsense_.client->send(dualsense_bridge::ledCommand(bridge_mac, r, g, b, player_leds, reset_game));
        } else if (!pad.usbip && !pad.id.empty()) {
            ensureDirectOutput(dualsense_).send(pad.id, pad.bluetooth, overlay.composeOutput(false));
#ifdef __APPLE__
            setGamepadLight(pad.id, r, g, b); // No device file to write to: SDL holds the pad.
#endif
        }
    }
    // Also push colours for attached BT+ pads whose Raw Input census hasn't arrived yet.
    int attached_slot = 0;
    for (const auto& mac : dualsense_.attached) {
        ++attached_slot;
        const auto key = dualsense_effects::normalizeMacKey(mac);
        if (key.empty() || present_keys.contains(key)) continue;
        present_keys.insert(key);
        ++ds_count;
        const auto it = settings_.dualsense_colors.find(key);
        const uint32_t configured = it != settings_.dualsense_colors.end() ? it->second : dualsense_effects::color_auto;
        const uint32_t rgb = dualsense_effects::resolveColor(configured, attached_slot, dualsense_.game_light);
        const uint8_t r = static_cast<uint8_t>((rgb >> 16) & 0xffu);
        const uint8_t g = static_cast<uint8_t>((rgb >> 8) & 0xffu);
        const uint8_t b = static_cast<uint8_t>(rgb & 0xffu);
        const uint8_t player_leds = dualsense_effects::playerLedMask(attached_slot);
        auto& overlay = dualsense_.overlays[key];
        overlay.has_user_led = true;
        overlay.user_r = r; overlay.user_g = g; overlay.user_b = b;
        overlay.has_user_player_leds = true;
        overlay.user_player_leds = player_leds;
        const std::pair<uint32_t, int> sig{rgb | (configured == dualsense_effects::color_off ? 0x01000000u : 0u), attached_slot};
        const auto prev = dualsense_.last_synced_led.find(key);
        if (!reset_game && prev != dualsense_.last_synced_led.end() && prev->second == sig) continue;
        dualsense_.last_synced_led[key] = sig;
        if (dualsense_.client)
            dualsense_.client->send(dualsense_bridge::ledCommand(mac, r, g, b, player_leds, reset_game));
    }
    for (auto it = dualsense_.last_synced_led.begin(); it != dualsense_.last_synced_led.end();) {
        if (!present_keys.contains(it->first)) it = dualsense_.last_synced_led.erase(it);
        else ++it;
    }
    dualsense_.dsx_pad_count.store(ds_count);
    dualsense_.dsx_battery.store(first_battery);
}

// Światło w kolorach gry: the colour of the focused game's cover, once the focus has rested on it.
void Launcher::tickGameLight(float dt) {
    if (!settings_.dualsense_game_light || theme_.open || anyActiveSession()) return; // A running game lights the pad itself.
    const bool pad = std::any_of(connected_pads_.begin(), connected_pads_.end(), [](const auto& p) { return p.connected && devices::dualSenseFamily(p.picture); });
    if (!pad && dualsense_.attached.empty()) return;
    const auto accent = selected_ < cards_.size() && isGame(cards_[selected_].game) ? renderer_.focusAccent() : std::nullopt;
    if (!accent) return; // No cover yet, or a tile that is no game: the last colour stays.
    const auto light = dualsense_effects::gameLight(*accent);
    if (dualsense_.game_light == light) { dualsense_.game_light_next.reset(); return; }
    if (dualsense_.game_light_next != light) { dualsense_.game_light_next = light; dualsense_.game_light_wait = 0; }
    if ((dualsense_.game_light_wait += dt) < 0.25f) return;
    dualsense_.game_light = light;
    dualsense_.game_light_next.reset();
    syncDualSenseColors();
}

void Launcher::syncDualSenseDsxServer() {
    if (!settings_.dualsense_dsx_udp || closing_) {
        dualsense_.dsx_server.stop();
        dualsense_.dsx_port_busy = false;
        return;
    }
    if (dualsense_.dsx_server.running()) return;
#ifndef LAUNCHME_UI_TEST
    const auto post = uiPost();
    auto* state = &dualsense_;
    const bool ok = dualsense_.dsx_server.start(
        6969,
        [post](const dualsense_effects::DsxPacket& packet) {
            post([packet](Launcher& app) { app.onDualSenseDsxPacket(packet); });
        },
        [state] {
            const int count = state->dsx_pad_count.load();
            return dsx_udp::StatusSnapshot{count > 0, state->dsx_battery.load(), count};
        });
    dualsense_.dsx_port_busy = !ok && dualsense_.dsx_server.portBusy();
#ifdef _WIN32
    // ArtOfRallyDSX reads the port before its first packet. Never overwrite another receiver's file.
    if (ok) {
        const std::filesystem::path file = LR"(C:\Temp\DualSenseX\DualSenseX_PortNumber.txt)";
        std::error_code ec;
        if (!std::filesystem::exists(file, ec) && !ec) {
            const auto port = std::to_string(dualsense_.dsx_server.port());
            atomic_file::write(file, std::span(reinterpret_cast<const uint8_t*>(port.data()), port.size()), false);
        }
    }
#endif
#endif
}

void Launcher::onDualSenseDsxPacket(const dualsense_effects::DsxPacket& packet) {
    if (!settings_.dualsense_dsx_udp || !packet.valid || packet.instructions.empty()) return;
    dualsense_.dsx_last_packet = GetTickCount64();
    struct Target {
        std::string key;
        std::string bridge_mac;
        std::wstring hid_path;
        bool bluetooth = false;
        bool usbip = false;
    };
    std::vector<Target> targets;
    std::set<std::string> seen;
    for (const auto& pad : connected_pads_) {
        if (!pad.connected || !devices::dualSenseFamily(pad.picture)) continue;
        const auto key = devices::padColorKey(pad);
        if (key.empty() || !seen.insert(key).second) continue;
        targets.push_back({key, bridgeMacForPad(dualsense_, pad), pad.id, pad.bluetooth, pad.usbip});
    }
    for (const auto& mac : dualsense_.attached) {
        const auto key = dualsense_effects::normalizeMacKey(mac);
        if (key.empty() || !seen.insert(key).second) continue;
        targets.push_back({key, mac, {}, false, true});
    }
    if (targets.empty()) return;

    struct Dirty {
        bool touched = false;
        bool cleared = false;
        dualsense_bridge::DsxBridgeUpdate bridge_update;
    };
    std::vector<Dirty> dirty(targets.size());

    for (const auto& instr : packet.instructions) {
        if (instr.controller_index < 0 || static_cast<size_t>(instr.controller_index) >= targets.size()) continue;
        const size_t idx = static_cast<size_t>(instr.controller_index);
        auto& overlay = dualsense_.overlays[targets[idx].key];
        const bool had_triggers = overlay.dsx_left_trigger || overlay.dsx_right_trigger;
        if (!overlay.applyDsx(instr) && instr.kind != dualsense_effects::DsxInstructionKind::reset_to_user) continue;
        auto& d = dirty[idx];
        d.touched = true;
        if (instr.kind == dualsense_effects::DsxInstructionKind::reset_to_user) {
            d.cleared = true;
            d.bridge_update = {};
            d.bridge_update.clear = true;
            (void)had_triggers;
        } else {
            d.cleared = false;
            d.bridge_update.clear = false;
            if (instr.kind == dualsense_effects::DsxInstructionKind::trigger_update) {
                if (instr.side == dualsense_effects::TriggerSide::left) d.bridge_update.left_trigger = instr.trigger_block;
                if (instr.side == dualsense_effects::TriggerSide::right) d.bridge_update.right_trigger = instr.trigger_block;
            } else if (instr.kind == dualsense_effects::DsxInstructionKind::rgb_update) {
                d.bridge_update.rgb = std::array<uint8_t, 3>{instr.r, instr.g, instr.b};
            } else if (instr.kind == dualsense_effects::DsxInstructionKind::player_led ||
                       instr.kind == dualsense_effects::DsxInstructionKind::player_led_new) {
                d.bridge_update.player_leds = instr.player_leds;
            } else if (instr.kind == dualsense_effects::DsxInstructionKind::mic_led) {
                d.bridge_update.mic_led = instr.mic_led;
            }
        }
    }

    for (size_t i = 0; i < targets.size(); ++i) {
        if (!dirty[i].touched) continue;
        const auto& t = targets[i];
        if (!t.bridge_mac.empty() && dualsense_.client) {
            dualsense_.client->send(dualsense_bridge::dsxCommand(t.bridge_mac, dirty[i].bridge_update));
        } else if (!t.usbip && !t.hid_path.empty()) {
            const auto& overlay = dualsense_.overlays[t.key];
            ensureDirectOutput(dualsense_).send(t.hid_path, t.bluetooth, overlay.composeOutput(dirty[i].cleared));
        }
    }
}

void Launcher::resetDualSenseGameOverrides() {
    dualsense_bridge::DsxBridgeUpdate clear;
    clear.clear = true;
    std::set<std::string> flushed_direct;
    for (auto& [key, overlay] : dualsense_.overlays) {
        if (!overlay.hasDsx()) continue;
        overlay.clearDsx();
        // Flush neutral triggers + user LEDs to any connected USB+ / plain BT pad.
        for (const auto& pad : connected_pads_) {
            if (!pad.connected || pad.usbip || !devices::dualSenseFamily(pad.picture)) continue;
            if (devices::padColorKey(pad) == key && !pad.id.empty()) {
                ensureDirectOutput(dualsense_).send(pad.id, pad.bluetooth, overlay.composeOutput(true));
                flushed_direct.insert(key);
                break;
            }
        }
    }
    if (dualsense_.client) {
        for (const auto& mac : dualsense_.attached)
            dualsense_.client->send(dualsense_bridge::dsxCommand(mac, clear));
    }
    // Reset native USB game LED ownership on BT+ bridge; USB+/BT pads with DSX were already flushed above.
    if (dualsense_.client && !dualsense_.attached.empty()) {
        for (const auto& pad : connected_pads_) {
            if (!pad.connected || !devices::dualSenseFamily(pad.picture)) continue;
            const auto bridge_mac = bridgeMacForPad(dualsense_, pad);
            if (bridge_mac.empty()) continue;
            const auto key = devices::padColorKey(pad);
            const auto it = settings_.dualsense_colors.find(key);
            const uint32_t configured = it != settings_.dualsense_colors.end() ? it->second : dualsense_effects::color_auto;
            const uint32_t rgb = dualsense_effects::resolveColor(configured, pad.player_index, dualsense_.game_light);
            dualsense_.client->send(dualsense_bridge::ledCommand(
                bridge_mac, static_cast<uint8_t>((rgb >> 16) & 0xffu), static_cast<uint8_t>((rgb >> 8) & 0xffu),
                static_cast<uint8_t>(rgb & 0xffu), dualsense_effects::playerLedMask(pad.player_index), true));
        }
    }
    (void)flushed_direct;
}

std::wstring Launcher::dualSenseDsxDescription() const {
    std::wstring text = tr(L"Adaptacyjne triggery i LED-y z modów DSX (np. Art of Rally, Cyberpunk, BeamNG) na USB+ i BT+.");
    if (!settings_.dualsense_dsx_udp) return text;
    if (dualsense_.dsx_port_busy) return text + L" · " + tr(L"Port 6969 zajęty przez inną aplikację");
    if (dualsense_.dsx_last_packet && GetTickCount64() - dualsense_.dsx_last_packet < 15000)
        return text + L" · " + tr(L"Aktywny mod");
    if (dualsense_.dsx_server.running()) return text + L" · " + tr(L"Nasłuchuje na 127.0.0.1:6969");
    return text;
}

std::wstring Launcher::dualSensePageSummary() const {
    const auto& status = dualsense_.status;
    if (settings_.dualsense_bt_bridge) {
        if (status && status->reboot_pending) return tr(L"Wymaga restartu komputera");
        if (dualSensePausedForGame()) return tr(L"Wyłączone na czas gry");
        return settings_.dualsense_dsx_udp ? L"BT+ · DSX" : L"BT+";
    }
    if (settings_.dualsense_dsx_udp) return L"DSX 6969";
    return tr(L"Wyłączone");
}
