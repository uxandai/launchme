// Shared controller discovery and the per-session TV offer or desktop settings shortcut.
#include "launcher.hpp"

desktop_ui::PadTip Launcher::controllerTip() const {
    using desktop_ui::PadTip;
    if (dualsense_.offer_pending && !dualsense_.offer_shown && !settings_.dualsense_bt_bridge &&
        !settings_.dualsense_bt_prompt_dismissed && !dualsense_.bluetooth_pads.empty() && dualsense_.status &&
        dualsense_.status->supported && dualsense_.status->bridge) return PadTip::dualsense;
    if (!steam_offer_shown_ && !settings_.steam_controller && !settings_.steam_controller_prompt_dismissed)
        for (const auto& pad : connected_pads_)
            if (pad.connected && pad.picture == devices::Picture::steam_controller2) return PadTip::steam;
    return PadTip::none;
}

void Launcher::controllerTipAction(bool dismiss) {
    const auto tip = controllerTip();
    if (tip == desktop_ui::PadTip::none) return;
    const bool steam = tip == desktop_ui::PadTip::steam;
    if (steam) steam_offer_shown_ = true;
    else { dualsense_.offer_pending = false; dualsense_.offer_shown = true; }
    if (dismiss) {
        (steam ? settings_.steam_controller_prompt_dismissed : settings_.dualsense_bt_prompt_dismissed) = true;
        settingsChanged();
    }
    desktopReflow();
    if (!dismiss) {
        openSettings();
        SettingsHit hit;
        hit.category = static_cast<int>(settings_ui::Category::gaming);
        hit.path.push_back(settings_ui::Page::controllers);
        if (!steam) hit.path.push_back(settings_ui::Page::dualsense);
        hit.id = steam ? settings_ui::Id::steam_controller : settings_ui::Id::dualsense_bt;
        settingsJumpTo(std::move(hit));
    }
}

void Launcher::showDualSenseOffer() {
    auto& state = dualsense_;
    if (state.offer_pending) {
        if (settings_.dualsense_bt_bridge || settings_.dualsense_bt_prompt_dismissed || state.offer_shown ||
            state.bluetooth_pads.empty() || (state.status && (!state.status->supported || !state.status->bridge)))
            state.offer_pending = false;
        else if (!state.status) { readDualSenseStatus(); return; }
    }
    if (desktop_mode_) return;
    const auto tip = controllerTip();
    if (tip == desktop_ui::PadTip::none) return;
    // Never over a game, a dialog, a menu, the screensaver or a launch; it waits until they are gone.
    if (!windowWatched() || pending_launch_ || topModal() != Modal::none || menu_open_ || quick_open_ ||
        screensaverActive() || gameOverlayOpen() || scanning_ || startup_hold_ || closing_) return;
    if (tip == desktop_ui::PadTip::steam) {
        steam_offer_shown_ = true;
        prompt_kind_ = PromptKind::steam_controller;
    } else {
        state.offer_pending = false;
        state.offer_shown = true;
        prompt_kind_ = PromptKind::dualsense_bt;
    }
    exit_prompt_ = 0;
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openPadMonitor() {
    auto& ui = dualsense_.setup;
    if (ui.open && !ui.testing()) return;
    if (!ui.open) ui = {};
    if (ui.effect) sendDualSenseTest(pad_test::stop);
    ui.return_mode = ui.pad_mode;
    ui.saved_focus = ui.focus;
    ui.focus = 0;
    ui.open = true;
    ui.checking = false;
    ui.pad_mode = dualsense_setup_ui::PadMode::monitor;
    ui.reading = {};
    ui.back_since = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}
