#include "../ui/snitch_layout.hpp"
// Kontrolery and Dźwięk on the bar as a compact menu over the button (Dostosuj wygląd → Pasek dolny / Nakładka →
// Menu kontrolerów i dźwięku: Kompaktowe), on the home's bar and on the Guide overlay's over a game, which then
// stays in front: the volume, mute and the output; the pads with their pictures, Połącz / Rozłącz and pairing. The
// pad, the keyboard and the mouse all drive it; its last row opens the full-screen panel. Geometry and rows:
// src/ui/device_popup.hpp; drawing: src/ui/device_popup_renderer.cpp.
#include "launcher.hpp"
#include "handheld_pad.hpp"
#include "../model/bridged_controllers.hpp"
#include "../ui/quick_menu.hpp"

#include <algorithm>
#include <cmath>

bool Launcher::devicePopupWanted() const {
    // Snitch's dock has a layout of its own: its buttons open the panels.
    return settings_.device_menu == AppSettings::DeviceMenu::compact && (gameOverlayOpen() || !snitchActive());
}

device_popup::Layout Launcher::devicePopupLayout() const {
    const bool overlay = device_popup_ && device_popup_->overlay;
    const auto view = overlay ? drawerViewport() : renderer_.viewport();
    const bool glass = overlayGlass() && (overlay || !desktop_mode_);
    if (overlay)
        return {view.width, quick_menu::guideCenter(view.width, overlay_selected_, glass), device_popup::bottom(view.height, overlay_motion_.bar, true, glass)};
    return {view.width, snitchActive() ? snitch_layout::dockX(view.width, quick_selected_, quick_menu::store_slots, settings_.screenshots_bar, quickBarMask()) :
        quick_menu::center(view.width, quick_selected_, quick_menu::store_slots, false, settings_.screenshots_bar, quickBarMask(), glass),
            device_popup::bottom(view.height, quick_progress_, false, glass)};
}

void Launcher::devicePopupRepaint() {
    if (device_popup_ && device_popup_->overlay) invalidateGameOverlay();
    else InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::openDevicePopup(devices::Panel panel, bool overlay) {
    device_popup_ = device_popup::State{};
    device_popup_->panel = panel;
    device_popup_->overlay = overlay;
    if (!device_service_ && runtime_started_) device_service_ = windowsDeviceService();
    if (device_service_) device_service_->open(panel);
    next_popup_poll_ = 0;
    device_popup_->rebuild(connected_pads_);
    for (const auto& pad : connected_pads_) requestControllerPicture(pad.picture);
    audio_.context();
    devicePopupRepaint();
}

void Launcher::closeDevicePopup() {
    if (!device_popup_) return;
    const bool overlay = device_popup_->overlay, friends = device_popup_->friends;
    device_popup_.reset();
    if (friends) {
        if (!friends_open_) { friends_token_->store(++friends_generation_); friend_pending_.clear(); } // Nobody waits for the answers.
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    // The full-screen panel behind (the launcher's, under a game's overlay) gets its own list back.
    if (device_service_) { if (devicesOpen()) device_service_->open(device_state_.panel); else device_service_->close(); }
    if (overlay) invalidateGameOverlay(); else InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::pollDevicePopup() {
    const bool popup = device_popup_ && !device_popup_->friends;
    if ((!popup && !panel_.devices) || !device_service_ || GetTickCount64() < next_popup_poll_) return;
    next_popup_poll_ = GetTickCount64() + 120;
    auto& state = popup ? *device_popup_ : *panel_.devices; // The compact menu, else the side panel's page.
    auto snapshot = device_service_->snapshot();
    if (state.panel == devices::Panel::audio && snapshot.revision && snapshot.revision == state.data.revision) return;
    controller_input_.enrich(snapshot.controllers);
    launcher_state::handheldPad(snapshot.controllers, settings_.handheld_mode);
    devices::mergeBridgedControllers(snapshot.controllers, dualsense_.attached);
    devices::assignDualSenseVisuals(snapshot.controllers, settings_.dualsense_colors);
    const bool first = !state.data.revision; // The page was opened before anything was known.
    auto& incoming = snapshot.audio[0];
    const auto& previous = state.data.audio[0];
    if (incoming.endpoint != previous.endpoint) volume_monitor_.refresh();
    // A volume or mute just sent stays as set until the service has applied it (no jump back while it works).
    if (state.pending > incoming.acknowledged && incoming.available && incoming.endpoint == previous.endpoint) {
        incoming.volume = previous.volume; incoming.muted = previous.muted;
    } else state.pending = 0;
    state.data = std::move(snapshot);
    for (const auto& [kind, bytes] : state.data.images) {
        if (!controller_images_.insert(static_cast<int>(kind)).second) continue;
        renderer_.setPlatformBadge(L"controller:" + std::to_wstring(static_cast<int>(kind)), bytes);
    }
    for (const auto& pad : state.data.controllers) requestControllerPicture(pad.picture);
    state.rebuild(connected_pads_);
    // Over a game the overlay's own renderer draws the menu: the pads' photos the launcher has, handed over.
    if (state.overlay && game_overlay_)
        for (const auto& row : state.rows)
            if (row.kind == device_popup::Kind::pad) game_overlay_->renderer().shareBadge(renderer_, L"controller:" + std::to_wstring(static_cast<int>(row.picture)));
    if (popup) { devicePopupRepaint(); return; }
    drawerPageRepaint();
    if (first && drawer_page_.page != drawer_page::Page::game && panel_.rail < 0) drawer_page_.reset(); // Its first row, the volume.
}

void Launcher::devicePopupVolume(float value) { if (device_popup_) deviceVolume(*device_popup_, value); }

void Launcher::deviceVolume(device_popup::State& state, float value) {
    auto& output = state.data.audio[0];
    if (!device_service_ || !output.available || state.data.busy) { navigationBoundary(); return; }
    value = std::round(std::clamp(value, 0.0f, 1.0f) * 100) / 100;
    if (std::abs(output.volume - value) < 0.005f) { navigationBoundary(); return; } // 0% or 100%.
    state.pending = ++audio_command_sequence_;
    output.volume = value;
    device_service_->submit({devices::Action::volume, output.endpoint, value, false, state.pending});
    next_popup_poll_ = 0;
    devicePopupRepaint();
}

void Launcher::devicePopupFull(devices::Panel panel) {
    const bool overlay = device_popup_ && device_popup_->overlay;
    closeDevicePopup();
    if (overlay) {
        const auto target = overlay_target_;
        overlayDashboard();
        openDevices(panel);
        overlay_return_ = target;
    } else {
        closeQuick();
        openDevices(panel);
    }
}

void Launcher::devicePopupAccept() {
    if (!device_popup_) return;
    auto& state = *device_popup_;
    if (state.selected < 0 || state.selected >= static_cast<int>(state.rows.size())) return;
    const auto row = state.rows[static_cast<size_t>(state.selected)];
    using Kind = device_popup::Kind;
    if (state.friends) { friendsPopupAccept(row); return; }
    if (row.kind == Kind::more) { devicePopupFull(state.panel); return; }
    if (row.kind == Kind::pair) { devicePopupFull(devices::Panel::bluetooth); return; }
    if (row.kind == Kind::volume && device_service_ && !state.data.busy) { // A on the slider gives it the focus (Left / Right: the volume); A again lets go.
        if (!state.data.audio[0].available) { navigationBoundary(); return; }
        state.editing = !state.editing;
        audio_.context();
        devicePopupRepaint();
        return;
    }
    deviceAct(state, row);
}

// Mute, an output or a pad's connection: from the compact menu or the side panel's page.
void Launcher::deviceAct(device_popup::State& state, const device_popup::Row& row) {
    using Kind = device_popup::Kind;
    if (!device_service_ || state.data.busy) { navigationBoundary(); return; }
    if (row.kind == Kind::mute) {
        auto& output = state.data.audio[0];
        if (!output.available) { navigationBoundary(); return; }
        state.pending = ++audio_command_sequence_;
        output.muted = !output.muted;
        device_service_->submit({devices::Action::mute, output.endpoint, output.muted ? 1.0f : 0.0f, false, state.pending});
    } else if (row.kind == Kind::output) {
        if (row.checked) { navigationBoundary(); return; }
        device_service_->submit({devices::Action::endpoint, row.id, 0, false});
    } else if (row.kind == Kind::pad) {
        if (row.target.empty()) { navigationBoundary(); return; } // Wired or Windows' own: nothing to do here.
        device_service_->submit({row.connected ? devices::Action::disconnect : devices::Action::connect, row.target});
    }
    audio_.context();
    state.rebuild(connected_pads_);
    next_popup_poll_ = 0;
    devicePopupRepaint();
}

void Launcher::devicePopupKey(WPARAM key, bool repeated) {
    if (!device_popup_) return;
    auto& state = *device_popup_;
    const int count = static_cast<int>(state.rows.size());
    const bool slider = state.selected >= 0 && state.selected < count && state.rows[static_cast<size_t>(state.selected)].kind == device_popup::Kind::volume;
    if (key == VK_ESCAPE || key == VK_BACK) {
        if (state.editing) { state.editing = false; audio_.back(); devicePopupRepaint(); return; } // The slider lets go first.
        closeDevicePopup(); audio_.back(); return;
    }
    if (key == VK_RETURN || key == VK_SPACE) { if (!repeated) devicePopupAccept(); return; }
    if (key == VK_LEFT || key == VK_RIGHT) {
        // The slider with the focus: Left / Right is the volume, 2% a step (held: the key's repeat). Elsewhere the menu
        // shuts and the bar's focus takes the step, to the next button.
        if (slider && state.editing) { devicePopupVolume(state.data.audio[0].volume + (key == VK_LEFT ? -0.02f : 0.02f)); return; }
        const bool overlay = state.overlay;
        closeDevicePopup();
        if (overlay) overlayKey(key, repeated);
        else quickMove(key == VK_LEFT ? -1 : 1);
        return;
    }
    if (key == VK_UP || key == VK_DOWN) {
        state.editing = false;
        const int next = state.selected + (key == VK_UP ? -1 : 1);
        if (next >= count) { if (!repeated) { closeDevicePopup(); audio_.context(); } return; } // Below the last row: the bar.
        if (next < 0) { navigationBoundary(); return; }
        state.selected = next;
        state.fresh = false;
        audio_.navigate();
        devicePopupRepaint();
    }
}

void Launcher::devicePopupClick(float x, float y) {
    if (!device_popup_) return;
    auto& state = *device_popup_;
    const auto layout = devicePopupLayout();
    const int index = layout.hit(state, x, y);
    if (index < 0) { closeDevicePopup(); return; } // Anywhere else shuts it, the bar's buttons included.
    state.selected = index;
    state.fresh = false;
    if (state.rows[static_cast<size_t>(index)].kind == device_popup::Kind::volume) {
        // On the track: the volume there, the slider keeping the focus; elsewhere on the row, as A.
        const auto track = layout.track(state, index);
        if (track.contains(x, y) && state.data.audio[0].available) {
            state.editing = true;
            devicePopupVolume((x - track.left) / (track.right - track.left));
            devicePopupRepaint();
            return;
        }
    } else state.editing = false;
    if (state.friends && state.rows[static_cast<size_t>(index)].connected && layout.chip(state, index).contains(x, y)) { friendsJoinFocused(); return; }
    devicePopupAccept();
}

bool Launcher::devicePopupHover(float x, float y) const {
    return device_popup_ && devicePopupLayout().hit(*device_popup_, x, y) >= 0;
}
