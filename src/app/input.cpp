// Gamepad and keyboard input that is not tied to one screen: the pad dispatch,
// short/hold gestures of Guide (Home) and Start (TAB), and the power menu.
#include "launcher.hpp"
#include "../library/steam_accounts.hpp"
#include "../ui/exit_prompt.hpp"
#ifndef _WIN32
#endif

#include <xinput.h>

#include <algorithm>
#include <cmath>

namespace {
uint64_t nowMs() { return GetTickCount64(); }
// The D-pad or the left stick as an arrow key, vertical first.
int padArrow(const PadReading& state, WORD buttons) {
    return (buttons & XINPUT_GAMEPAD_DPAD_UP) || state.y > 16000 ? VK_UP :
        (buttons & XINPUT_GAMEPAD_DPAD_DOWN) || state.y < -16000 ? VK_DOWN :
        (buttons & XINPUT_GAMEPAD_DPAD_LEFT) || state.x < -16000 ? VK_LEFT :
        (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || state.x > 16000 ? VK_RIGHT : 0;
}
// Milliseconds between repeats of a held arrow key: Windows' keyboard repeat rate (0..31 = ~2.5..30
// a second, 31 by default); ~30 a second elsewhere.
ULONGLONG keyRepeatInterval() {
#ifdef _WIN32
    DWORD speed = 31;
    if (!SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &speed, 0)) speed = 31;
    const double rate = 2.5 + std::min<DWORD>(speed, 31) * (27.5 / 31.0);
    return static_cast<ULONGLONG>(std::lround(1000.0 / rate));
#else
    return 33;
#endif
}
}

// --- Modal layers -----------------------------------------------------------

Launcher::Modal Launcher::topModal() const {
    if (exit_prompt_) return Modal::exit_prompt;
    if (power_menu_) return Modal::power_menu;
    if (profiles_.sign_in.open) return Modal::sign_in;
    if (tour_.open) return Modal::tour;
    return topDialog();
}

Launcher::Modal Launcher::topDialog() const {
    if (whats_new_.open) return Modal::whats_new; // Shown alone, right after an update's restart.
    if (aurelia_ui_.open) return fileBrowserOpen() ? Modal::file_browser : Modal::aurelia; // Its library picker opens over it.
    if (theme_.open) return Modal::theme_studio;
    if (companion_.picker.open) return Modal::companion_picker;
    if (fileBrowserOpen()) return Modal::file_browser; // Opened from the panels below it.
    if (libraryDialogOpen()) return Modal::library_dialog;
    if (identifyOpen()) return Modal::identify; // Also over Dodaj / Edytuj grę ("Zidentyfikuj grę" under its poster).
    if (customEditorOpen()) return Modal::custom_editor;
    if (metadataOpen()) return Modal::metadata; // From the game's menu.
    if (bulkCoversOpen()) return Modal::bulk_covers;
    if (dualSenseSetupOpen()) return Modal::dualsense_setup;
    if (gogInstallOpen()) return Modal::gog_install;
    if (emuSetupOpen()) return Modal::emulator_setup; // Over Ustawienia → Emulacja.
    if (recompOpen()) return Modal::recomp; // Recompy's game screen, over the Stores.
    if (notification_center_.open) return Modal::notifications; // Centrum powiadomień.
    if (profile_.open) return Modal::profile; // Over any screen, from the drawer.
    if (moonlight_.dialog.open) return Modal::stream_dialog;
    if (manual_.open) return Modal::game_manual;
    return Modal::none;
}

bool Launcher::homeKeyIsGuide() const {
    // The desktop window keeps Home for its lists and fields; the pad's Guide still works there.
    if (desktop_mode_) return false;
    // The installer and the power menu leave Home to the Guide gesture (short: menu, hold: power).
    const auto modal = topModal();
    return (modal == Modal::none || modal == Modal::power_menu || modal == Modal::gog_install || modal == Modal::recomp || modal == Modal::emulator_setup) &&
           !searching() && !editingSecret() && !editingArtworkSearch() && !customEditorOpen() && !metadataOpen() && !fileBrowserOpen();
}

void Launcher::soundKey(WPARAM key, bool down) {
    if (!key) { audio_.releaseDirections(); return; }
    if ((key < VK_LEFT || key > VK_DOWN) && key != VK_PRIOR && key != VK_NEXT) return;
    if (down) audio_.holdDirection(static_cast<int>(key));
    else audio_.releaseDirection(static_cast<int>(key));
}

bool Launcher::modalKey(WPARAM key, bool repeated) {
    art_pointer_card_.reset();
    artwork_hover_cell_ = -1;
    if (trailer_fullscreen_) {
        if (key == VK_F11 || key == VK_F8) return false;
        if (!repeated && (key == VK_ESCAPE || key == VK_BACK || key == 'T' || key == VK_RETURN || key == VK_SPACE))
            closeTrailerFullscreen();
        return true;
    }
    if (key == VK_HOME && homeKeyIsGuide()) return false;
    switch (topModal()) {
    case Modal::none: return false;
    case Modal::exit_prompt: exitPromptKey(key, repeated); break;
    case Modal::power_menu: powerMenuKey(key, repeated); break;
    case Modal::sign_in: signInKey(key, repeated); break;
    case Modal::tour: tourKey(key, repeated); break;
    case Modal::file_browser: fileBrowserKey(key, repeated); break;
    case Modal::library_dialog: libraryDialogKey(key, repeated); break;
    case Modal::custom_editor:
        if (desktop_mode_ && !custom_editor_.dropdown.open && !custom_editor_.limit_open && desktopTextKey(key)) return true;
        customEditorKey(key, repeated);
        break;
    case Modal::metadata:
        if (desktop_mode_ && desktopTextKey(key)) return true;
        metadataKey(key, repeated);
        break;
    case Modal::bulk_covers: bulkCoversKey(key, repeated); break;
    case Modal::dualsense_setup: dualSenseSetupKey(key, repeated); break;
    case Modal::identify: identifyKey(key, repeated); break;
    case Modal::gog_install: gogInstallKey(key, repeated); break;
    case Modal::recomp: recompKey(key, repeated); break;
    case Modal::companion_picker: companionPickerKey(key, repeated); break;
    case Modal::theme_studio: themeStudioKey(key, repeated); break;
    case Modal::notifications: notificationsKey(key, repeated); break;
    case Modal::profile: profileKey(key, repeated); break;
    case Modal::stream_dialog: streamDialogKey(key, repeated); break;
    case Modal::game_manual: manualKey(key, repeated); break;
    case Modal::aurelia: aureliaKey(key, repeated); break;
    case Modal::whats_new: if (!repeated || key == VK_UP || key == VK_DOWN) whatsNewKey(key); break;
    }
    return true;
}

// --- Gestures ---------------------------------------------------------------

void Launcher::toggleFriendsDrawer() {
    if (launchAnimationActive() || emulationIntroActive()) return;
    // A dialog keeps the keys: nothing opens under it. (The walkthrough opens the drawer itself to show it.)
    if (exit_prompt_ || power_menu_ || topDialog() != Modal::none || pending_launch_) return;
    // These screens use TAB/Start for their own focus switching.
    if (cropOpen() || devicesOpen() || artworkOpen() || settingsOpen()) return;
    if (friends_open_) { closeFriends(); return; }
    closeQuick();
    closeCategoryMenu();
    dismissMenu();
    friends_open_ = true;
    if (desktop_mode_ && !gameOverlayOpen()) friends_progress_ = 1.0f;
    friends_list_ = false; // Opens on the dashboard tiles, Steam friends tile focused.
    plugin_drawer_active_ = false; renderer_.resetPluginThumbnails(0);
    drawer_page_ = {};
    dashboard_tile_ = 0;
    dashboard_scroll_ = 0;
    if (const auto layout = dashboardLayout(); !layout.items.empty()) dashboard_tile_ = layout.items.front().source;
    clock_check_at_ = 0;
    audio_.drawer();
    loadFriends();
    startDashboardPoll();
    if (panelCombined()) panelShow(panelGameKey().empty() ? side_panel::Section::widgets : side_panel::Section::game);
}

void Launcher::openAudioShortcut() {
    if (launchAnimationActive() || emulationIntroActive()) return;
    if (topModal() != Modal::none || pending_launch_) return;
    if (devicesOpen() && device_state_.panel == devices::Panel::audio) { back(); return; }
    openDevices(devices::Panel::audio);
}

void Launcher::openGuideMenu() {
    if (launchAnimationActive() || emulationIntroActive()) return;
    if (identifyOpen()) return;
    // Modal panels keep their input (and unsaved text) until closed.
    if (exit_prompt_ || pending_launch_ || gogInstallOpen() || installCardOpen() || customEditorOpen() || metadataOpen() || fileBrowserOpen()) return;
    if (power_menu_) { closePowerMenu(); return; }
    if (mainTabsFocused()) { mainTabFocus(main_tabs::no_focus); return; }
    if (flixRailFocused()) { flixRailFocus(-1); return; }
    if (quick_open_) { closeQuick(); return; }
    if (panelCombined() && friends_open_) { closeFriends(); return; }
    // The desktop window: the pad's Guide button takes the launcher to Tryb TV (like Big Picture).
    if (desktop_mode_) { setDesktopMode(false); return; }
    // Like a console Home button: peel every open screen/overlay through the same
    // path as Back (so Settings save, panels close their services), then show the bar.
    for (int layer = 0; layer < 8; ++layer) {
        const bool home = screen_ == ScreenMode::shelves && !friends_open_ && !category_menu_open_ &&
                          !menu_open_ && !(xmbActive() && xmb_row_ >= 0) && !(flixActive() && flix_row_ > 0) &&
                          !(metroActive() && metro_page_ > 0) &&
                          !(libraryControls() && (library_controls_.open() || library_controls_.focus >= 0 || library_controls_.search));
        if (home) break;
        back();
    }
    if (screen_ != ScreenMode::shelves) return; // A screen refused to close (e.g. applying artwork).
    if (!xmbActive() && category_ != 0) showCategory(0);
    if (panelCombined()) toggleFriendsDrawer(); else if (mainTabs()) openMainMore(); else openQuick();
}

void Launcher::tabDown(bool repeated) {
    if (cropOpen()) { if (!repeated) cropTab(GetKeyState(VK_SHIFT) & 0x8000 ? -1 : 1); return; }
    if (devicesOpen()) { if (!repeated) deviceColumn(GetKeyState(VK_SHIFT) & 0x8000 ? -1 : device_state_.audio_column ? -1 : 1); return; }
    if (artworkOpen()) {
        if (!repeated && !artwork_state_.applying) {
            if (!artwork_state_.search_focus && !artwork_state_.gallery) { artwork_state_.search_focus = true; artwork_state_.query_selected = true; }
            else if (artwork_state_.search_focus) {
                if (artwork_state_.results_mode && !artwork_state_.games.empty()) { artwork_state_.search_focus = false; artwork_state_.gallery = true; }
                else if (!artwork_state_.results_mode) { artwork_state_.search_focus = false; artwork_state_.gallery = !artwork_state_.assets.empty(); }
                else leaveArtworkSearch(); // An unsearched edit: back to the gallery.
            }
            else artwork_state_.gallery = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (settingsOpen()) {
        if (!repeated && !settings_state_.editing && !color_editor_.open) {
            if (settings_state_.options) settings_state_.options = false;
            else settings_state_.enter(static_cast<int>(settings_rows_.size()));
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (!repeated) tab_key_.update(true, nowMs());
}

void Launcher::tabUp() {
    if (tab_key_.update(false, nowMs()) == HoldGesture::Event::press) toggleFriendsDrawer();
}

void Launcher::cancelTabHold() { tab_key_.swallow(false); home_key_.swallow(false); }

void Launcher::homeDown(bool repeated) {
    if (!repeated) home_key_.update(true, nowMs());
}

void Launcher::homeUp() {
    if (home_key_.update(false, nowMs()) == HoldGesture::Event::press) openGuideMenu();
}

// Holds fire while the key is still down, so the frame loop checks them.
void Launcher::pollHoldGestures() {
    const auto now = nowMs();
    dashboardPollHold(now);
    if (tab_key_.down() && tab_key_.update(true, now) == HoldGesture::Event::hold) { noteUserInput(); openAudioShortcut(); }
    if (home_key_.down() && home_key_.update(true, now) == HoldGesture::Event::hold) { noteUserInput(); openPowerMenu(); }
}

// --- Power menu -------------------------------------------------------------

void Launcher::openPowerMenu() {
    if (identifyOpen()) return;
    if (exit_prompt_ || pending_launch_) return;
    dismissMenu(); closeQuick(); closeCategoryMenu(); closeFriends(); cancelEnterHold();
    hud_menu_ = false;
    power_items_ = power_menu::items(power_actions_(), profiles_.store.people.size() > 1);
    if (gameOverlayOpen()) std::erase(power_items_, power_menu::Item::switch_profile);
    if (gameOverlayOpen()) std::erase(power_items_, power_menu::Item::tv_mode); // Over a game: the window stays as it is.
    if (gameOverlayOpen() || settingsOpen()) std::erase(power_items_, power_menu::Item::settings);
    if (gameOverlayOpen() || desktop_mode_ || theme_.open) std::erase(power_items_, power_menu::Item::customize);
    if (profiles_.sign_in.open) // "Kto gra?": nobody has come in, so only what ends the launcher or acts on the computer.
        for (const auto item : {power_menu::Item::switch_profile, power_menu::Item::settings, power_menu::Item::customize, power_menu::Item::tv_mode}) std::erase(power_items_, item);
    power_menu_ = 0;
    power_confirm_.reset();
    audio_.context();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closePowerMenu() {
    power_menu_.reset();
    power_confirm_.reset();
    hud_menu_ = false; hud_menu_rows_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::powerMenuMove(int amount) {
    if (!power_menu_ || !powerMenuCount()) return;
    const int next = std::clamp(*power_menu_ + amount, 0, static_cast<int>(powerMenuCount()) - 1);
    if (next == *power_menu_) { navigationBoundary(); return; }
    power_menu_ = next;
    power_confirm_.reset();
    hudMenuFollow();
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::powerMenuAccept() {
    if (hud_menu_) { hudMenuApply(0); return; }
    if (!power_menu_ || *power_menu_ >= static_cast<int>(power_items_.size())) return;
    const auto item = power_items_[*power_menu_];
    if (power_menu::systemAction(item) && power_confirm_ != item) {
        power_confirm_ = item;
        warnSuspendedLost(item);
        audio_.context();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    closePowerMenu();
    if (item == power_menu::Item::cancel) return;
    if (item == power_menu::Item::settings) { openSettings(); return; }
    if (item == power_menu::Item::switch_profile) { openSignIn(); return; }
    if (item == power_menu::Item::customize) { themeStudio(true); return; }
    // Same path as the window's close button: suspended games still ask first.
    if (item == power_menu::Item::exit) { quit_requested_ = true; PostMessageW(hwnd_, WM_CLOSE, 0, 0); return; }
    if (item == power_menu::Item::tv_mode) { setDesktopMode(!desktop_mode_); return; }
    // Windows may end the session without destroying the window: persist first.
    if (settings_dirty_) saveSettings();
    saveLibraryPreferences();
    if (!power_(static_cast<PowerAction>(item)))
        showNotification(NotificationKind::error, tr(L"Windows odrzucił polecenie zasilania"), power_menu::label(item));
}

void Launcher::powerMenuKey(WPARAM key, bool repeated) {
    if (hud_menu_ && (key == VK_LEFT || key == VK_RIGHT || key == 'A' || key == 'D')) hudMenuApply(key == VK_LEFT || key == 'A' ? -1 : 1); // A value, a switch.
    else if (key == VK_UP || key == VK_LEFT || key == 'W' || key == 'A') powerMenuMove(-1);
    else if (key == VK_DOWN || key == VK_RIGHT || key == 'S' || key == 'D') powerMenuMove(1);
    else if ((key == VK_RETURN || key == VK_SPACE) && !repeated) powerMenuAccept();
    else if (key == VK_ESCAPE || key == VK_BACK) closePowerMenu();
}

void Launcher::powerMenuClick(float x, float y) {
    const auto layout = powerMenuGeometry();
    const int choice = layout.hit(x, y);
    if (choice >= 0) { power_menu_ = choice + (hud_menu_ ? hud_menu_first_ : 0); powerMenuAccept(); }
    else if (!layout.panel().contains(x, y)) closePowerMenu();
}

power_menu::Geometry Launcher::powerMenuGeometry() const {
    const auto view = renderer_.viewport();
    return powerMenuGeometryFor(view.width, view.height);
}

// --- Gamepad ----------------------------------------------------------------

WORD Launcher::overlayPadPair() const {
    switch (settings_.overlay_pad) {
    case AppSettings::OverlayPad::view_menu: return XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START;
    case AppSettings::OverlayPad::sticks: return XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB;
    case AppSettings::OverlayPad::guide: break;
    }
    return 0;
}

void Launcher::controllerNavigate(int direction) {
    if (!direction) { pad_edge_direction_ = 0; return; }
    navigation_edge_ = false;
    const auto modal = topModal();
    if (modal == Modal::exit_prompt) exitPromptMove(direction / 2);
    else if (modal == Modal::power_menu) powerMenuMove(direction / 2);
    else if (std::abs(direction) == 1) navigate(direction);
    else {
        const int amount = direction / 2;
        if (friends_open_) friendsMove(amount);
        else if (category_menu_open_) categoryMenuMove(amount);
        else if (menu_open_) menuMove(amount);
        else changeCategory(amount);
    }
    if (navigation_edge_) {
        if (pad_edge_direction_ != direction) boundary_feedback_();
        pad_edge_direction_ = direction;
    } else pad_edge_direction_ = 0;
}

void Launcher::controller() {
    controller(controller_input_.read());
}

void Launcher::controller(const PadReading& reading) {
    if (closing_) return;
    const auto polled = GetTickCount64();
    auto& monitor = dualsense_.setup;
    if (monitor.open && monitor.pad_mode == dualsense_setup_ui::PadMode::monitor && topModal() == Modal::dualsense_setup) {
        const auto& prev = monitor.reading;
        const bool changed = prev.connected != reading.connected || prev.id != reading.id || prev.buttons != reading.buttons ||
            prev.x != reading.x || prev.y != reading.y || prev.rx != reading.rx || prev.ry != reading.ry ||
            prev.l2 != reading.l2 || prev.r2 != reading.r2 || prev.left_trigger != reading.left_trigger;
        if (changed) noteUserInput();
        controller_buttons_ = reading.buttons;
        controller_direction_ = 0;
        if (!reading.connected || !(reading.buttons & XINPUT_GAMEPAD_B)) monitor.back_since = 0;
        else if (!monitor.back_since || prev.id != reading.id) monitor.back_since = polled;
        else if (polled - monitor.back_since >= 1000) dualSenseSetupClose();
        if (changed) monitor.reading = reading;
        if (changed || monitor.back_since) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
#ifndef _WIN32
    // Steam's desktop layout turns the pad into keys only while the client runs; looked for every 2 s
    // while there is a pad.
    if (reading.connected && (!pad_echo_checked_ || polled - pad_echo_checked_ >= 2000)) {
        pad_echo_checked_ = polled;
        pad_key_echo_.enable(steam_accounts::runningSteamProcess() != 0);
    }
#endif
    pad_key_echo_.pad(reading.connected, reading.buttons, reading.x, reading.y, reading.left_trigger, polled);
    if (pollScreenshotPad(reading)) { controller_buttons_ = reading.buttons; return; }
    const PadReading state = padCursor(reading); // Tryb TV's pad cursor takes the sticks and triggers it uses.
    const bool held_direction = state.connected && ((state.buttons & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT |
        XINPUT_GAMEPAD_DPAD_RIGHT)) || std::abs(static_cast<int>(state.x)) > 16000 || std::abs(static_cast<int>(state.y)) > 16000);
    const int layer = static_cast<int>(topModal()) * 4096 + static_cast<int>(screen_) * 32 + (keyboard_.open ? 1 : 0) +
                      (menu_open_ ? 2 : 0) + (quick_open_ ? 4 : 0) + (friends_open_ ? 8 : 0) + (category_menu_open_ ? 16 : 0);
    // Only a direction already held before the layer opened is latched; one pressed now acts.
    if (layer != pad_layer_) {
        if (held_direction && pad_direction_held_ && pad_layer_ != -1) pad_direction_latched_ = true;
        pad_layer_ = layer;
    }
    pad_direction_held_ = held_direction;
    // For the sounds a pad's direction is a held key of its own (ids apart from the keyboard's).
    if (const int arrow = held_direction ? padArrow(state, state.buttons) : 0; arrow != pad_sound_direction_) {
        if (pad_sound_direction_) audio_.releaseDirection(0x10000 + pad_sound_direction_);
        if (arrow) audio_.holdDirection(0x10000 + arrow);
        pad_sound_direction_ = arrow;
    }
    if (pad_direction_latched_ && !held_direction) pad_direction_latched_ = false;
    if (!pad_direction_latched_) { controllerInput(state); return; }
    PadReading still = state;
    still.buttons &= static_cast<WORD>(~(XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT));
    still.x = still.y = 0;
    controllerInput(still);
}

void Launcher::controllerInput(const PadReading& state) {
    if (closing_) return;
    const auto now = GetTickCount64();
    if (!state.connected) {
        controllerNavigate(0);
        controller_input_.stopRumble();
        if (pad_connected_ && now - pad_last_seen_ >= 450) {
            pad_connected_ = false;
            controller_direction_ = 0;
            controller_buttons_ = 0;
            pad_guide_.swallow(false); pad_start_.swallow(false);
            if (dashboard_press_source_ == 2) dashboardCancelPress();
            if (pad_enter_hold_ || settings_hold_) cancelEnterHold();
        }
        return;
    }
    pad_last_seen_ = now;
    const WORD buttons = state.buttons;
    // L2/LT is an edge of its own (no free bit in `buttons`); it opens and closes the companion.
    const bool left_trigger = state.left_trigger && !controller_left_trigger_;
    controller_left_trigger_ = state.left_trigger;
    const auto swallow = [&] {
        if (dashboard_press_source_ == 2) dashboardCancelPress();
        if (pad_enter_hold_ || settings_hold_) cancelEnterHold();
        controllerNavigate(0);
        controller_input_.stopRumble();
        // An already-held button on reconnection/refocus must never act on its release.
        controller_buttons_ = buttons;
        controller_direction_ = 0;
        pad_guide_.swallow(buttons & pad_guide);
        pad_start_.swallow(buttons & XINPUT_GAMEPAD_START);
    };
    if (!pad_connected_ || controller_id_ != state.id) {
        const bool fresh = pad_connected_ && state.switched_from_idle && !controller_buttons_;
        controller_id_ = state.id;
        controller_name_ = state.name;
        // Connection toasts come from the WGI/HID census, including inactive/second pads.
        pad_connected_ = true;
        // A newly connected pad can already be held. An idle pad that was
        // present on the previous poll is switching focus with a new press.
        if (!fresh) { swallow(); return; }
        controller_direction_ = 0;
        pad_guide_.swallow(false);
        pad_start_.swallow(false);
    }
    if (webPad(state, now)) { // Launchme's browser or Discord in front: all of the pad is its own.
        pad_guide_.swallow(buttons & pad_guide); pad_start_.swallow(buttons & XINPUT_GAMEPAD_START);
        controllerNavigate(0); controller_direction_ = 0; controller_buttons_ = buttons;
        return;
    }
    if (browser_ && browser_->owns(overlay_backend_.foreground())) {
        // The owned browser is a separate foreground HWND. Its input must never navigate
        // or launch a game on the disabled Glance window beneath it.
        const auto pressed=[&](WORD button) { return (buttons&button) && !(controller_buttons_&button); };
        pad_guide_.swallow(buttons&pad_guide); pad_start_.swallow(buttons&XINPUT_GAMEPAD_START);
        if (pressed(XINPUT_GAMEPAD_B)) browser_->command(BrowserWindow::Command::close);
        else if (pressed(XINPUT_GAMEPAD_A)) browser_->command(BrowserWindow::Command::accept);
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) browser_->command(BrowserWindow::Command::back);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) browser_->command(BrowserWindow::Command::forward);
        else if (pressed(XINPUT_GAMEPAD_Y)) browser_->command(BrowserWindow::Command::reload);
        if (pressed(XINPUT_GAMEPAD_DPAD_LEFT)) browser_->command(BrowserWindow::Command::previous_button);
        if (pressed(XINPUT_GAMEPAD_DPAD_RIGHT)) browser_->command(BrowserWindow::Command::next_button);
        const int direction=(buttons&XINPUT_GAMEPAD_DPAD_UP) || state.y>16000 ? -1 :
            (buttons&XINPUT_GAMEPAD_DPAD_DOWN) || state.y<-16000 ? 1 : 0;
        if (direction && (direction!=controller_direction_ || now>=controller_repeat_)) {
            browser_->scroll(direction*100); controller_repeat_=now+65; noteUserInput();
        }
        controller_direction_=direction; controller_buttons_=buttons; return;
    }
    if (gameOverlayOpen()) {
        if (overlay_closing_) { swallow(); return; }
        const auto foreground = overlayFront();
        if (!foreground) { swallow(); return; } // Transient focus handoff / secure desktop.
        if (!overlayForeground(foreground)) { closeGameOverlay(false); swallow(); return; }
        if (overlay_pause_) overlay_pause_->padHeld(buttons != 0);
        const auto pressed = [&](WORD button) { return (buttons & button) && !(controller_buttons_ & button); };
        // The configured pair (View + Menu, L3 + R3) closes the overlay it opened.
        const WORD pair = overlayPadPair();
        if (pair && (buttons & pair) == pair && (controller_buttons_ & pair) != pair) {
            pad_start_.swallow(buttons & XINPUT_GAMEPAD_START); dismissGameOverlay(); swallow(); return;
        }
        const auto guide = pad_guide_.update(buttons & pad_guide, now);
        if (guide == HoldGesture::Event::press) { overlayKey(VK_HOME); swallow(); return; }
        if (guide == HoldGesture::Event::hold && !power_menu_) { openPowerMenu(); invalidateGameOverlay(); }
        pad_start_.swallow(buttons & XINPUT_GAMEPAD_START); // Options belongs to the game, even over Guide.
        const int direction = padArrow(state, buttons);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            overlayKey(direction); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        dashboardPollHold(now);
        const bool widget_release = !(buttons & XINPUT_GAMEPAD_A) && (controller_buttons_ & XINPUT_GAMEPAD_A);
        if (game_switcher_) {
            // Przełącz grę picks on A's release: on the press the picked game would come forward with A still
            // down and act on it (games read the pad whatever window is in front; the keyboard goes to one).
            if (pressed(XINPUT_GAMEPAD_A)) switcher_release_ = true;
            else if (widget_release && std::exchange(switcher_release_, false)) overlayKey(VK_RETURN);
            else if (pressed(XINPUT_GAMEPAD_B)) overlayKey(VK_ESCAPE);
        } else {
            if (widget_release) dashboardPress(2, false, now);
            if (friends_open_) dashboardStick(state.ry, now); // The right stick scrolls the widgets.
            if (pressed(XINPUT_GAMEPAD_A) && !dashboardPress(2, true, now)) overlayKey(VK_RETURN);
            else if (pressed(XINPUT_GAMEPAD_B)) overlayKey(VK_ESCAPE);
            else if (pressed(XINPUT_GAMEPAD_BACK) && !power_menu_ && !device_popup_ && !friendChatOpen()) { overlayDashboard(); swallow(); return; }
            else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) overlayKey(VK_PRIOR);
            else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) overlayKey(VK_NEXT);
            else if (pressed(XINPUT_GAMEPAD_X) && (friendsJoinFocused() || dashboardSecondary())) invalidateGameOverlay();
        }
        controller_direction_ = direction; controller_buttons_ = buttons;
        return;
    }
    if (emulationIntroActive()) {
        // Skip works even when the emulator grabbed Windows foreground underneath our topmost cover.
        constexpr WORD skip_mask = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y;
        if ((buttons & skip_mask) & ~controller_buttons_) dismissEmulationIntro();
        swallow(); return;
    }
    if (overlay_backend_.foreground() != hwnd_) {
        if (dashboard_press_source_ == 2) dashboardCancelPress();
        if (!settings_.guide_overlay || !settings_.guide_menu) {
            // No game in play: Guide is the way home from wherever a pad user ended up (a store's
            // sign-in page in the browser, a client window, Explorer from "Otwórz folder").
            // While a game runs it stays the game's (or Steam's) without the experimental overlay.
            if (settings_.guide_menu && settings_.guide_home && !anyActiveSession() && !pending_launch_) {
                const auto guide = pad_guide_.update(buttons & pad_guide, now);
                pad_start_.swallow(buttons & XINPUT_GAMEPAD_START);
                controllerNavigate(0); controller_input_.stopRumble();
                controller_buttons_ = buttons; controller_direction_ = 0;
                if (guide == HoldGesture::Event::press) bringToFront();
                return;
            }
            swallow(); return;
        }
        controllerNavigate(0); controller_input_.stopRumble();
        // Guide (or the pair chosen in Settings) is the only global pad shortcut. Options/Start belongs to
        // the game. Face buttons and sticks stay with the game until the overlay is open.
        const WORD pair = overlayPadPair();
        const bool pair_pressed = pair && (buttons & pair) == pair && (controller_buttons_ & pair) != pair;
        const auto guide = pad_guide_.update(buttons & pad_guide, now);
        pad_start_.swallow(buttons & XINPUT_GAMEPAD_START);
        controller_buttons_ = buttons; controller_direction_ = 0;
        if (pair) {
            if (pair_pressed) toggleGameOverlay(false); // The bottom bar, as the keyboard shortcut opens it.
            return;
        }
        if (guide == HoldGesture::Event::press || guide == HoldGesture::Event::hold) {
            toggleGameOverlay(false); // The bottom bar, as every overlay shortcut opens it.
            if (guide == HoldGesture::Event::hold && gameOverlayOpen()) { openPowerMenu(); invalidateGameOverlay(); }
        }
        return;
    }
    if (bootInputHeld()) {
        constexpr WORD skip_mask = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y |
                                   XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK;
        if ((buttons & skip_mask) & ~controller_buttons_) dismissBootVideo();
        swallow(); return;
    }
    if (launchAnimationActive()) {
        // B gives the start up, X hides its picture (once it is past the press that started it).
        const auto fresh = buttons & ~controller_buttons_;
        if (fresh & XINPUT_GAMEPAD_B) cancelGameLaunch(); else if (fresh & XINPUT_GAMEPAD_X) dismissLaunchAnimation();
        swallow(); return;
    }
    // Screensaver: any button or stick ends it (A opens the shown game, LB/RB step); the waking input is swallowed until released.
    const bool stick = std::abs(state.x) > screensaver::stick_threshold || std::abs(state.y) > screensaver::stick_threshold;
    if (screensaverVerdict(saver_gate_.pad(buttons, stick || state.left_trigger, screensaverPadActions()))) { swallow(); return; }
    // Any pad activity restarts the screensaver's idle period, also buttons without an action here.
    if (buttons != controller_buttons_ || stick || left_trigger) last_input_ = std::chrono::steady_clock::now();
    if ((buttons & ~controller_buttons_) || stick || left_trigger) {
        pad_input_ = true; // A field reached now brings up the keyboard.
        art_pointer_card_.reset();
        artwork_hover_cell_ = -1;
    }
    const auto pressed = [&](WORD button) { return (buttons & button) && !(controller_buttons_ & button); };
    if (pressed(XINPUT_GAMEPAD_A)) notePress();
    const auto vertical = [&] {
        return (buttons & XINPUT_GAMEPAD_DPAD_UP) || state.y > 16000 ? -2 : (buttons & XINPUT_GAMEPAD_DPAD_DOWN) || state.y < -16000 ? 2 : 0;
    };
    if (trailer_fullscreen_) {
        pad_guide_.swallow(buttons & pad_guide); pad_start_.swallow(buttons & XINPUT_GAMEPAD_START);
        if (pressed(XINPUT_GAMEPAD_B) || pressed(XINPUT_GAMEPAD_A) || pressed(XINPUT_GAMEPAD_BACK) ||
            (pressed(XINPUT_GAMEPAD_RIGHT_THUMB) && !(buttons & XINPUT_GAMEPAD_LEFT_THUMB)))
            closeTrailerFullscreen();
        controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    // Guide/PS and Start/Options: short press vs hold, above every screen but the exit prompt.
    if (bulkCoversOpen() || dualSenseSetupOpen() || identifyOpen() || profiles_.sign_in.open || tour_.open || libraryDialogOpen() || keyboard_.open || companion_.picker.open || whats_new_.open ||
        profile_.open || aurelia_ui_.open) { // The keyboard: Start = "Gotowe".
        pad_guide_.swallow(buttons & pad_guide); pad_start_.swallow(buttons & XINPUT_GAMEPAD_START);
    } else if (!exit_prompt_) {
        const auto guide = pad_guide_.update(settings_.guide_menu && (buttons & pad_guide), now);
        if (guide == HoldGesture::Event::press) { noteUserInput(); openGuideMenu(); }
        else if (guide == HoldGesture::Event::hold) { noteUserInput(); openPowerMenu(); }
        const auto start = pad_start_.update(buttons & XINPUT_GAMEPAD_START, now);
        if (start == HoldGesture::Event::press) { noteUserInput(); toggleFriendsDrawer(); }
        else if (start == HoldGesture::Event::hold) { noteUserInput(); openAudioShortcut(); }
    }
    if (const bool answer = pressed(XINPUT_GAMEPAD_LEFT_THUMB); noticeOffers() && (answer || pressed(XINPUT_GAMEPAD_RIGHT_THUMB)) &&
        (buttons & (XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB)) != (XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB) && noticePress(answer ? 0 : 1)) { // A call, over any dialog.
        noteUserInput(); controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (modalPad(state, buttons, now)) return;
    if (pressed(XINPUT_GAMEPAD_LEFT_THUMB) && !(buttons & XINPUT_GAMEPAD_RIGHT_THUMB) && !notifications_.empty() && notifications_.front().undo) { // L3: the toast's "Cofnij".
        noteUserInput(); undoLast();
        controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (pressed(XINPUT_GAMEPAD_LEFT_THUMB) && !(buttons & XINPUT_GAMEPAD_RIGHT_THUMB) && finderShown() && !menu_open_ && !friends_open_ && !quick_open_) { // L3: Szukaj's "Tylko zainstalowane".
        noteUserInput(); toggleFinderInstalled();
        controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (pressed(XINPUT_GAMEPAD_RIGHT_THUMB) && !(buttons & XINPUT_GAMEPAD_LEFT_THUMB) && bigBoxReachable()) { // R3: the box's other side.
        noteUserInput(); bigBoxTurn();
        controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (pressed(XINPUT_GAMEPAD_RIGHT_THUMB) && !(buttons & XINPUT_GAMEPAD_LEFT_THUMB) && trailerFullscreenSupported()) {
        if (trailerFullscreenReady()) { noteUserInput(); openTrailerFullscreen(); }
        controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (pressed(XINPUT_GAMEPAD_BACK) && screen_ == ScreenMode::shelves && homeOverlayAvailable()) { // View / Select / Share: the focused row's library.
        noteUserInput(); viewButton(); controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (pressed(pad_right_trigger) && glanceAvailable()) {
        noteUserInput(); openGlance(); controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (left_trigger && companionAvailable()) {
        noteUserInput(); openCompanion(); controller_buttons_ = buttons; controller_direction_ = 0; return;
    }
    if (companionOpen() && !friends_open_) {
        // Her chat: D-pad/stick between Back, the suggestions and the field; A picks, B or L2 closes,
        // X types, Y asks what to play, LB/RB scroll the conversation.
        const int direction = padArrow(state, buttons);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput();
            companionMove(direction == VK_LEFT ? -1 : direction == VK_RIGHT ? 1 : 0, direction == VK_UP ? -1 : direction == VK_DOWN ? 1 : 0);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (left_trigger || pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); back(); }
        else if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); companionAccept(); }
        else if (pressed(XINPUT_GAMEPAD_X)) {
            noteUserInput();
            if (companion_.chat.mind && !companion_.chat.mind_confirm) companionMindDeleteConfirm(true);
            else if (companion_.chat.feed && companion_.feed.view.typing()) openKeyboard();
            else if (!companion_.chat.confirm && !companion_.chat.viewer && !companion_.chat.mind && !companion_.chat.feed) openKeyboard();
        }
        else if (pressed(XINPUT_GAMEPAD_Y)) { noteUserInput(); companionQuick(); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) { noteUserInput(); companionScroll(1); }
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) { noteUserInput(); companionScroll(-1); }
        controller_direction_ = direction; controller_buttons_ = buttons; return;
    }
    if (glanceOpen() && !friends_open_) {
        const int direction = vertical() ? vertical() : (buttons & XINPUT_GAMEPAD_DPAD_LEFT) || state.x < -16000 ? -1 :
            (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || state.x > 16000 ? 1 : 0;
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); controllerNavigate(direction); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) glanceStepSection(-1);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) glanceStepSection(1);
        else if (pressed(XINPUT_GAMEPAD_A)) glanceAccept();
        else if (pressed(XINPUT_GAMEPAD_B)) back();
        controller_direction_ = direction; controller_buttons_ = buttons; return;
    }
    if (screenshotsOpen() && !friends_open_) {
        const int direction = vertical() ? vertical() : (buttons & XINPUT_GAMEPAD_DPAD_LEFT) || state.x < -16000 ? -1 :
            (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || state.x > 16000 ? 1 : 0;
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); controllerNavigate(direction); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) screenshotsKey(VK_PRIOR);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) screenshotsKey(VK_NEXT);
        else if (pressed(XINPUT_GAMEPAD_X)) screenshotsKey(VK_DELETE);
        else if (pressed(XINPUT_GAMEPAD_Y)) screenshotsOpenDropdown(!screenshots_.ui.dropdown_open);
        else if (pressed(XINPUT_GAMEPAD_A)) screenshotsAccept();
        else if (pressed(XINPUT_GAMEPAD_B)) screenshotsBack();
        controller_direction_ = direction; controller_buttons_ = buttons; return;
    }
    if (musicPlayerOpen() && !friends_open_) {
        const int dx = (buttons & XINPUT_GAMEPAD_DPAD_LEFT) || state.x < -16000 ? -1 :
                       (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || state.x > 16000 ? 1 : 0;
        const int dy = vertical();
        const int dir = dy ? (dy * 2) : dx;
        if (dir && (dir != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput();
            musicPad(dy ? 0 : dx, dy, false, false, false, false, false, false);
            controller_repeat_ = now + (dir != controller_direction_ ? 280 : 150);
        }
        if (pressed(XINPUT_GAMEPAD_A) || pressed(XINPUT_GAMEPAD_B) || pressed(XINPUT_GAMEPAD_X) ||
            pressed(XINPUT_GAMEPAD_Y) || pressed(XINPUT_GAMEPAD_LEFT_SHOULDER) || pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) {
            noteUserInput();
            musicPad(0, 0, pressed(XINPUT_GAMEPAD_A), pressed(XINPUT_GAMEPAD_B), pressed(XINPUT_GAMEPAD_X),
                     pressed(XINPUT_GAMEPAD_Y), pressed(XINPUT_GAMEPAD_LEFT_SHOULDER), pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER));
        }
        controller_direction_ = dir; controller_buttons_ = buttons; return;
    }
    if (friendChatOpen()) {
        // A friend's conversation in the drawer: up/down scroll it (up from its top reaches Back),
        // A types (or takes Back), B returns to the list, X the keyboard, Y reconnects, LB/RB a page.
        const int direction = vertical();
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); friendChatKey(direction < 0 ? VK_UP : VK_DOWN, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 120);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); friendsAccept(); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); closeFriendChat(); audio_.navigate(); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); friend_chat_.back_focus = false; openKeyboard(); }
        else if (pressed(XINPUT_GAMEPAD_Y)) { noteUserInput(); friendChatReconnect(); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) friendChatScroll(-320);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) friendChatScroll(320);
        controller_direction_ = direction; controller_buttons_ = buttons; return;
    }
    if (friends_open_ && panelCombined() && (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER) || pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER))) {
        noteUserInput(); panelStep(pressed(XINPUT_GAMEPAD_LEFT_SHOULDER) ? -1 : 1);
        controller_buttons_ = buttons; return;
    }
    // Y: the focused game's menu on every screen (as a held A). In Settings: a row's own value back to the default.
    if (pressed(XINPUT_GAMEPAD_Y)) { noteUserInput(); if (settingsOpen()) settingsResetFocused(); else openContextMenu(); }
    // The drawers, the quick bar and the category menu keep LB/RB from leaking to the screens behind them.
    const bool home_shoulders = ((metroActive() || psfiveActive()) && !menu_open_ && !friends_open_ && !quick_open_ && !category_menu_open_) ||
        (homeShoulderCategories() && !menu_open_ && !friends_open_ && !quick_open_ && !category_menu_open_);
    const bool main_shoulders = mainTabsReady() && !friends_open_;
    const bool shoulders_page = !friends_open_ && (main_shoulders || settingsOpen() || artworkOpen() || cropOpen() || devicesOpen() || home_shoulders ||
                                (downloadsOpen() && downloads_state_.multipleDrives()) ||
                                ((libraryTabsShown() || catalogShown()) && !menu_open_) || (storeTabsShown() && !pluginPageTyping()) || finderShown());
    const int shoulder = pressed(XINPUT_GAMEPAD_LEFT_SHOULDER) ? -1 : pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER) ? 1 : 0;
    if (main_shoulders) { // The launcher's tabs; the triggers step the library's category.
        if (shoulder) { noteUserInput(); mainTabStep(shoulder); controller_buttons_ = buttons; return; }
        const int step = left_trigger ? -1 : pressed(pad_right_trigger) ? 1 : 0;
        if (step && (screen_ == ScreenMode::library || showcaseActive())) { noteUserInput(); mainCategoryStep(step); controller_buttons_ = buttons; return; }
    }
    if (cropOpen()) {
        if (shoulder) cropTab(shoulder);
        if (pressed(XINPUT_GAMEPAD_X)) cropReset();
    } else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); if (friendsJoinFocused() || dashboardSecondary()) {} else if (recentSearchFocused()) askForgetSearch(); else if (settingsOpen() && !settings_state_.editing && !settings_state_.at(settings_ui::Page::settings_search)) openSettingsSearch(); else openKeyboard(); } // The search, everywhere: Settings has its own.
    if (shoulder && !friends_open_ && settingsOpen() && !settings_state_.editing) { noteUserInput(); settingsShoulder(shoulder); }
    if (shoulder && !friends_open_ && artworkOpen()) artworkPage(shoulder);
    if (shoulder && !friends_open_ && devicesOpen()) deviceColumn(shoulder);
    if (shoulder && !friends_open_ && downloadsOpen() && downloads_state_.multipleDrives()) { noteUserInput(); downloadsCycleStorage(shoulder); }
    if (shoulder && finderShown() && !menu_open_ && !friends_open_ && !quick_open_) { noteUserInput(); finderGroupStep(shoulder); }
    if (shoulder && !friends_open_ && storeTabsShown() && !pluginPageTyping()) { noteUserInput(); switchStoreTab(shoulder); }
    if (shoulder && !friends_open_ && (libraryTabsShown() || catalogShown()) && !menu_open_) { noteUserInput(); switchLibraryTab(shoulder); } // Kinowy / Przegląd categories.
    if (shoulder && !friends_open_ && home_shoulders) { noteUserInput(); homePage(shoulder); } // Metro pages, PSfive tabs, the other layouts' categories.
    if (friends_open_) dashboardStick(state.ry, now); // The right stick scrolls widgets that do not fit.
    if (boxShown()) bigBoxStick(state.rx, state.ry); // It turns the box.
    int direction = 0;
    if (buttons & XINPUT_GAMEPAD_DPAD_LEFT || (!shoulders_page && (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER)) || state.x < -16000) direction = -1;
    if (buttons & XINPUT_GAMEPAD_DPAD_RIGHT || (!shoulders_page && (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER)) || state.x > 16000) direction = 1;
    if (const int up_down = vertical()) direction = up_down;
    if (direction != controller_direction_) { controllerNavigate(0); pad_direction_since_ = now; }
    if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
        noteUserInput();
        if (pad_enter_hold_) cancelEnterHold(); // Moving away while A is held: neither the menu nor a launch.
        controllerNavigate(direction);
        // A held direction repeats as a held arrow key does (Windows' keyboard repeat rate, ~30 a second
        // by default): a row of games is crossed as fast with the pad as with the keyboard.
        // A volume slider glides instead: 1% about every 30 ms after a short pause (~0..100% in 3 s).
        const bool volume = std::abs(direction) == 1 && volumeSliderFocused();
        controller_repeat_ = now + (volume ? (direction != controller_direction_ ? 260 : 30) :
                                    direction != controller_direction_ ? 280 : keyRepeatInterval());
    }
    dashboardPollHold(now);
    if (!(buttons & XINPUT_GAMEPAD_A) && (controller_buttons_ & XINPUT_GAMEPAD_A)) {
        dashboardPress(2, false, now);
        if (settings_hold_) { settings_hold_ = false; settingsActivate(); } // Let go before the lift: the row's page.
        // A released before the hold opened the game's menu: a plain press.
        if (pad_enter_hold_) {
            pad_enter_hold_ = false;
            if (enter_held_) { enter_held_ = false; if (!menu_open_) accept(); }
        }
    }
    if (pressed(XINPUT_GAMEPAD_A) && !dashboardPress(2, true, now)) {
        noteUserInput();
        if (friends_open_) friendsAccept();
        else if (mainTabsFocused()) mainTabAccept();
        else if (settingsOpen()) { if (homeRowHoldable()) beginSettingsHold(); else settingsActivate(); } // Held on a home row: lift it.
        else if (flixRailFocused()) flixRailAccept(flix_rail_focus_);
        else if (quick_open_) quickAccept();
        else if (category_menu_open_) categoryMenuAccept();
        else if (menu_open_) menuAccept();
        else if (acceptHoldsForMenu()) {
            // As a held Enter: tick() opens the game's menu after enter_hold_seconds.
            pad_enter_hold_ = enter_held_ = true;
            enter_started_ = std::chrono::steady_clock::now();
        } else accept();
    }
    if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); back(); }
    controller_direction_ = direction;
    controller_buttons_ = buttons;
}

bool Launcher::modalPad(const PadReading& state, WORD buttons, ULONGLONG now) {
    const auto pressed = [&](WORD button) { return (buttons & button) && !(controller_buttons_ & button); };
    const auto modal = topModal();
    if (modal == Modal::exit_prompt || modal == Modal::power_menu) {
        const int direction = (buttons & XINPUT_GAMEPAD_DPAD_UP) || state.y > 16000 ? -2 : (buttons & XINPUT_GAMEPAD_DPAD_DOWN) || state.y < -16000 ? 2 : 0;
        const bool power = modal == Modal::power_menu;
        if (direction != controller_direction_) controllerNavigate(0);
        if (direction && (direction != controller_direction_ || (power && now >= controller_repeat_))) {
            noteUserInput();
            controllerNavigate(direction);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 110);
        }
        controller_direction_ = direction;
        if (power && hud_menu_) { // The widget's options: Left / Right change the row's value or switch.
            if (pressed(XINPUT_GAMEPAD_DPAD_LEFT)) { noteUserInput(); hudMenuApply(-1); }
            else if (pressed(XINPUT_GAMEPAD_DPAD_RIGHT)) { noteUserInput(); hudMenuApply(1); }
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); if (power) powerMenuAccept(); else exitPromptAccept(); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); if (power) closePowerMenu(); else exitPromptKey(VK_ESCAPE, false); }
        controller_buttons_ = buttons;
        return true;
    }
    if (keyboard_.open && !textFieldActive()) closeKeyboard(); // Its field closed underneath (Esc, a click).
    int direction = padArrow(state, buttons);
    if (keyboard_.open) {
        // On-screen keyboard above its field's dialog: D-pad/stick pick a key (rows wrap), A types it,
        // X erases, Y a space, LB/RB move the caret, L3 is shift, Start confirms ("Gotowe"), B hides the keyboard.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput();
            keyboardMove(direction == VK_LEFT ? -1 : direction == VK_RIGHT ? 1 : 0, direction == VK_UP ? -1 : direction == VK_DOWN ? 1 : 0);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 110);
        }
        // X repeats while held, as Backspace does (not the press that opened the keyboard: openKeyboard()).
        const bool erase = (buttons & XINPUT_GAMEPAD_X) && (pressed(XINPUT_GAMEPAD_X) || now >= keyboard_erase_repeat_);
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); keyboardPress(osk::focused(keyboard_)); }
        else if (erase) {
            noteUserInput(); keyboardPress({osk::Kind::backspace});
            keyboard_erase_repeat_ = now + (pressed(XINPUT_GAMEPAD_X) ? 420 : 70);
        } else if (pressed(XINPUT_GAMEPAD_Y)) { noteUserInput(); keyboardPress({osk::Kind::space, L' '}); }
        else if (pressed(XINPUT_GAMEPAD_START)) { noteUserInput(); keyboardDone(); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); closeKeyboard(); audio_.back(); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_THUMB)) { noteUserInput(); keyboardPress({osk::Kind::shift}); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) { noteUserInput(); keyboardCaret(-1); }
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) { noteUserInput(); keyboardCaret(1); }
        else if (pressed(pad_right_trigger) && customEditorOpen() && !custom_editor_.suggestions.empty()) {
            noteUserInput();
            customEditorAcceptSuggestion(keyboard_.row == -1 ? keyboard_.key : 0);
        }
        controller_direction_ = direction; controller_buttons_ = buttons;
        return true;
    }
    switch (modal) {
    case Modal::aurelia:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); aureliaKey(direction, false); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 150);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); aureliaKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); aureliaKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X) && !aurelia_ui_.input_hint.empty()) { aurelia_ui_.back_focus = false; aurelia_ui_.input_focus = true; openKeyboard(); }
        else if (pressed(XINPUT_GAMEPAD_Y)) aureliaKey(VK_F5, false);
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) aureliaScroll(-4);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) aureliaScroll(4);
        break;
    case Modal::whats_new: // Co nowego: D-pad/stick scroll, A or B closes it.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); whatsNewKey(direction);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 90);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); whatsNewKey(VK_RETURN); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); closeWhatsNew(); }
        break;
    case Modal::notifications:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); notificationsKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 140);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); notificationsKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B) || pressed(XINPUT_GAMEPAD_BACK)) { noteUserInput(); notificationsKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); notificationsKey(VK_DELETE, false); }
        else if (pressed(XINPUT_GAMEPAD_Y)) { noteUserInput(); toggleNotificationsDnd(); }
        break;
    case Modal::stream_dialog:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); streamDialogKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 130);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); streamDialogAccept(); }
        else if (pressed(XINPUT_GAMEPAD_B) || pressed(XINPUT_GAMEPAD_BACK)) { noteUserInput(); closeStreamDialog(); }
        break;
    case Modal::profile:
        // Profil: D-pad/stick move between its games and platforms, A opens one, B closes it, LB/RB
        // scroll a screen up or down.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); profileKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 150);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); profileKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B) || pressed(XINPUT_GAMEPAD_BACK)) { noteUserInput(); profileKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); if (recap_.open) recapSave(); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) { noteUserInput(); profileKey(VK_PRIOR, false); }
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) { noteUserInput(); profileKey(VK_NEXT, false); }
        break;
    case Modal::theme_studio:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); themeStudioKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 120);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); themeStudioKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); themeStudioKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); themeStudioKey(VK_DELETE, false); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) { noteUserInput(); themeStudioKey(VK_PRIOR, false); }
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) { noteUserInput(); themeStudioKey(VK_NEXT, false); }
        break;
    case Modal::companion_picker:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); companionPickerKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); companionPickerKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); companionPickerKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) companionPickerKey(VK_PRIOR, false);
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) companionPickerKey(VK_NEXT, false);
        break;
    case Modal::bulk_covers:
        controllerNavigate(0);
        direction = (buttons & XINPUT_GAMEPAD_DPAD_LEFT) || state.x < -16000 ? VK_LEFT : // Horizontal first: its buttons are a row.
            (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || state.x > 16000 ? VK_RIGHT :
            (buttons & XINPUT_GAMEPAD_DPAD_UP) || state.y > 16000 ? VK_UP :
            (buttons & XINPUT_GAMEPAD_DPAD_DOWN) || state.y < -16000 ? VK_DOWN : 0;
        if (direction && direction != controller_direction_) bulkCoversKey(direction, false);
        if (pressed(XINPUT_GAMEPAD_A)) bulkCoversKey(VK_RETURN, false);
        else if (pressed(XINPUT_GAMEPAD_B)) bulkCoversKey(VK_ESCAPE, false);
        break;
    case Modal::dualsense_setup:
        controllerNavigate(0);
        tickDualSenseDirectTest(&state);
        direction = (buttons & XINPUT_GAMEPAD_DPAD_LEFT) || state.x < -16000 ? VK_LEFT : // Its buttons are a row.
            (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || state.x > 16000 ? VK_RIGHT : 0;
        if (dualsense_.setup.testing() && !direction)
            direction = (buttons & XINPUT_GAMEPAD_DPAD_UP) || state.y > 16000 ? VK_UP :
                (buttons & XINPUT_GAMEPAD_DPAD_DOWN) || state.y < -16000 ? VK_DOWN : 0;
        if (direction && direction != controller_direction_) { noteUserInput(); dualSenseSetupKey(direction, false); }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); dualSenseSetupKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); dualSenseSetupKey(VK_ESCAPE, false); }
        break;
    case Modal::file_browser:
        // File picker: D-pad/stick move (lists repeat faster), A opens or picks, B goes one folder
        // up (at "Ten komputer" it cancels), LB/RB page, Y shows hidden files, X picks the open folder.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); fileBrowserKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 110);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); fileBrowserKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); fileBrowserKey(VK_BACK, false); }
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) { noteUserInput(); fileBrowserKey(VK_PRIOR, false); }
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) { noteUserInput(); fileBrowserKey(VK_NEXT, false); }
        else if (pressed(XINPUT_GAMEPAD_Y)) { noteUserInput(); fileBrowserButton(file_browser::Button::hidden); }
        else if (pressed(XINPUT_GAMEPAD_X) && file_browser_.folderMode()) { noteUserInput(); fileBrowserButton(file_browser::Button::choose_folder); }
        break;
    case Modal::library_dialog:
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); libraryDialogKey(direction, false); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); libraryDialogKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); libraryDialogKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); openKeyboard(); } // Name or games filter.
        break;
    case Modal::sign_in:
        // "Kto gra?": D-pad/stick move, A chooses a person or presses the pad's key, X erases, B goes back.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); signInKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); signInPress(); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); signInKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_Y) && signInPower()) { noteUserInput(); openPowerMenu(); }
        else if (pressed(XINPUT_GAMEPAD_X) && profiles_.sign_in.pin) { noteUserInput(); signInKey(VK_BACK, false); }
        else if (pressed(XINPUT_GAMEPAD_START) && profiles_.sign_in.pin && !signInLength()) { noteUserInput(); signInTry(); }
        break;
    case Modal::tour:
        // Walkthrough: D-pad/stick move between its buttons or layout tiles, A confirms, B goes back.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); tourKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); tourKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); tourKey(VK_ESCAPE, false); }
        break;
    case Modal::emulator_setup:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); emuSetupKey(direction, false); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); emuSetupKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); emuSetupKey(VK_ESCAPE, false); }
        break;
    case Modal::recomp:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); recompKey(direction, false); controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); recompKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); recompKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); recompKey(VK_DELETE, false); } // Takes a file back out.
        break;
    case Modal::gog_install:
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            gogInstallKey(direction, false); controller_repeat_ = now + 230;
        }
        if (pressed(XINPUT_GAMEPAD_A)) gogInstallKey(VK_RETURN, false);
        if (pressed(XINPUT_GAMEPAD_B)) gogInstallKey(VK_ESCAPE, false);
        break;
    case Modal::custom_editor:
        controllerNavigate(0);
        // D-pad moves between fields and buttons, A activates, B cancels.
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); customEditorKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); customEditorKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); customEditorKey(VK_ESCAPE, false); }
        else if (custom_editor_.dropdown.open || custom_editor_.limit_open) break; // An open list, one's own frame limit: the D-pad, A and B alone.
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); openKeyboard(); } // The focused field, else the name.
        // LB / RB: the tabs "Uruchamianie", "Skrypty" (and "Mody").
        else if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER) && custom_editor_.tabs()) { noteUserInput(); customEditorTabStep(-1); }
        else if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER) && custom_editor_.tabs()) { noteUserInput(); customEditorTabStep(1); }
        break;
    case Modal::game_manual:
        // The case in the hand: D-pad / left stick between its buttons, A presses, B puts it back (shuts it
        // first when open); the right stick turns it, LB / RB a quarter turn (in the manual: the pages),
        // R3 shows its inside (again: shuts it).
        controllerNavigate(0);
        manualStick(state.rx, state.ry);
        if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) { noteUserInput(); manualKey(VK_PRIOR, false); }
        if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) { noteUserInput(); manualKey(VK_NEXT, false); }
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); manualKey(direction, direction == controller_direction_);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 200);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); manualKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B) || pressed(XINPUT_GAMEPAD_BACK)) { noteUserInput(); manualKey(VK_ESCAPE, false); }
        break;
    case Modal::metadata:
        // Edytuj metadane: D-pad moves between fields and buttons, A types into a field (the on-screen
        // keyboard) or presses a button, X brings the keyboard up, B closes it.
        controllerNavigate(0);
        if (direction && (direction != controller_direction_ || now >= controller_repeat_)) {
            noteUserInput(); metadataKey(direction, false);
            controller_repeat_ = now + (direction != controller_direction_ ? 280 : 170);
        }
        if (pressed(XINPUT_GAMEPAD_A)) { noteUserInput(); metadataKey(VK_RETURN, false); }
        else if (pressed(XINPUT_GAMEPAD_B)) { noteUserInput(); metadataKey(VK_ESCAPE, false); }
        else if (pressed(XINPUT_GAMEPAD_X)) { noteUserInput(); openKeyboard(); }
        break;
    default: return false; // No layer; the identify dialog takes the screen's paths (D-pad, A, B, X).
    }
    controller_direction_ = direction; controller_buttons_ = buttons;
    return true;
}

bool Launcher::padKeyEcho(WPARAM key) {
    const auto now = GetTickCount64();
    // Steam's key can come before the next poll sees the button: read the pad now before letting it through.
    if (pad_key_echo_.enabled() && PadKeyEcho::padKey(key) && !pad_key_echo_.swallow(key, now)) {
        const auto reading = controller_input_.read();
        pad_key_echo_.pad(reading.connected, reading.buttons, reading.x, reading.y, reading.left_trigger, now);
    }
    pad_echo_char_ = pad_key_echo_.swallow(key, now);
    return pad_echo_char_;
}

bool Launcher::padCharEcho(wchar_t character) {
    if (!std::exchange(pad_echo_char_, false)) return false;
    return character == L'\r' || character == L'\b' || character == L'\t' || character == 0x1B || character == L' ';
}
