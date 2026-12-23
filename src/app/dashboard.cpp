#include "launcher.hpp"
#include <cmath>

namespace board = friends_layout::dashboard;

board::Layout Launcher::dashboardLayout() const {
    // Indexed like board::Tile, then the plugins' widgets and the FPS reading's old slot (FPS gry is part of
    // Wydajność, "perf", now: its index stays reserved, empty). Over a game the profile (a whole page) is not
    // offered: its slot stays, empty, so the plugins' indices do not move.
    const bool overlay = gameOverlayOpen();
    const bool profile = !overlay;
    const bool editing = dashboardEditing();
    std::vector<std::string> ids{"steam", "discord", "perf", "", profile ? "profile" : "", "media", "downloads", "controllers", "audio",
                                 powerWidgetOffered() ? "battery" : "", networkWidgetOffered() ? "network" : ""};
    for (const auto& w : plugin_widgets_) ids.push_back(w.plugin + "/" + w.item.id);
    if (settings_.game_fps) ids.push_back("");
    auto saved = settings_.widget_layout;
    const auto placedAlready = [&](std::string_view id) { return std::any_of(saved.begin(), saved.end(), [&](const auto& p) { return p.id == id; }); };
    // Zasilanie stands beside Wydajność, where a tile's room is free, until the widgets are arranged by hand.
    if (powerWidgetOffered() && !placedAlready("battery") && !placedAlready("perf"))
        for (const char* id : {"steam", "discord", "perf", "battery"}) if (!placedAlready(id)) saved.push_back({id, widgets::Size::square});
    if (!profile || placedAlready("profile")) return {ids, saved, !overlay, editing};
    // Not placed yet (a new profile, or one from before it existed): the others keep their places
    // and the profile comes after them, as a wide tile.
    auto placed = saved;
    for (const auto& id : ids)
        if (!id.empty() && id != "profile" && std::none_of(placed.begin(), placed.end(), [&](const auto& p) { return p.id == id; }))
            placed.push_back({id, board::Layout::defaultSize(id)});
    placed.push_back({"profile", widgets::Size::wide});
    return {ids, placed, !overlay, editing};
}

// Organizing: X / Delete moves the focused widget to Nieaktywne (drawn as an icon at the bottom) and back.
bool Launcher::dashboardToggleHidden() {
    if (!dashboardEditing() || dashboard_tile_ < 0 || dashboard_press_source_) return false;
    const auto layout = dashboardLayout();
    const auto* item = layout.find(dashboard_tile_);
    if (!item) return false;
    auto& saved = settings_.widget_layout;
    auto found = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == item->id; });
    if (found == saved.end()) { saved.push_back({item->id, item->size}); found = saved.end() - 1; }
    found->hidden = !found->hidden;
    if (!found->hidden) {
        // Back among the shown ones: at the end of them, as an icon (resized as any other).
        auto preference = *found;
        preference.size = widgets::Size::icon;
        saved.erase(found);
        const auto first_hidden = std::find_if(saved.begin(), saved.end(), [](const auto& p) { return p.hidden; });
        saved.insert(first_hidden, preference);
    }
    settings_dirty_ = true; drawer_glide_.valid = false;
    dashboardEnsureVisible();
    audio_.navigate(); invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

// The right stick scrolls a drawer taller than the screen (the focus stays where it is).
void Launcher::dashboardStick(int16_t ry, uint64_t now) {
    const uint64_t last = dashboard_stick_at_;
    dashboard_stick_at_ = now;
    if (!dashboardShown() || std::abs(static_cast<int>(ry)) < 7000) return;
    const float dt = last && now > last ? std::min(0.1f, static_cast<float>(now - last) / 1000.0f) : 0.016f;
    const float amount = (static_cast<float>(std::abs(static_cast<int>(ry))) - 7000.0f) / (32767.0f - 7000.0f);
    const auto layout = dashboardLayout();
    const float before = dashboard_scroll_;
    dashboard_scroll_ = std::clamp(dashboard_scroll_ - (ry > 0 ? 1.0f : -1.0f) * (180.0f + 1100.0f * amount * amount) * dt,
                                   0.0f, layout.maxScroll(drawerViewport().height));
    if (dashboard_scroll_ != before) { noteUserInput(); invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); }
}

bool Launcher::dashboardEditing() const {
    return dashboard_editing_ && dashboardShown();
}

void Launcher::dashboardEnsureVisible() {
    const auto layout = dashboardLayout();
    const auto r = layout.tile(dashboard_tile_);
    const float height = drawerViewport().height;
    if (board::toolbar(dashboard_tile_)) dashboard_scroll_ = 0;
    else {
        if (r.top < board::grid_top + dashboard_scroll_) dashboard_scroll_ = r.top - board::grid_top;
        if (r.bottom > height - board::bottom_room + dashboard_scroll_) dashboard_scroll_ = r.bottom - height + board::bottom_room;
    }
    dashboard_scroll_ = std::clamp(dashboard_scroll_, 0.0f, layout.maxScroll(height));
}

void Launcher::dashboardCancelPress() {
    const bool pointer = dashboard_press_source_ == 3;
    dashboard_press_source_ = 0; dashboard_pressed_tile_ = -1; dashboard_grabbed_ = false;
    if (pointer && GetCapture() == frameWindow()) ReleaseCapture();
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::dashboardEdit(bool editing) {
    dashboardCancelPress();
    if (dashboard_editing_ == editing) return;
    dashboard_editing_ = editing;
    dashboard_edit_at_ = GetTickCount64();
    if (editing) {
        if (plugin_command_pending_) { ++plugin_command_generation_; plugin_command_pending_ = false; }
        // Preserve unavailable plugins; their positions/sizes survive disable/re-enable.
        const auto layout = dashboardLayout();
        // Bound stale preferences from repeatedly installing different plugins.
        for (auto i = settings_.widget_layout.begin(); settings_.widget_layout.size() > 64 && i != settings_.widget_layout.end();) {
            if (std::none_of(layout.items.begin(), layout.items.end(), [&](const auto& item) { return item.id == i->id; })) i = settings_.widget_layout.erase(i);
            else ++i;
        }
        for (const auto& item : layout.items)
            if (std::none_of(settings_.widget_layout.begin(), settings_.widget_layout.end(), [&](const auto& p) { return p.id == item.id; }))
                settings_.widget_layout.push_back({item.id, item.size});
    } else {
        // A widget left in Nieaktywne: the focus goes back to the first shown one.
        const auto layout = dashboardLayout();
        if (dashboard_tile_ >= 0 && !layout.find(dashboard_tile_))
            dashboard_tile_ = layout.items.empty() ? board::reorganize : layout.items.front().source;
        if (settings_dirty_) saveSettings();
    }
    drawer_glide_.valid = false;
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::dashboardReorder(int target) {
    if (!dashboardEditing() || target < 0 || target == dashboard_tile_) return;
    const auto layout = dashboardLayout();
    const auto find = [&](int source) { return std::find_if(layout.items.begin(), layout.items.end(), [&](const auto& i) { return i.source == source; }); };
    const auto from = find(dashboard_tile_), to = find(target);
    if (from == layout.items.end() || to == layout.items.end() || from->hidden != to->hidden) return;
    auto& saved = settings_.widget_layout;
    const auto a = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == from->id; });
    const auto b = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == to->id; });
    if (a == saved.end() || b == saved.end()) return;
    // Insert at the target's position, shifting intervening widgets, not their identities.
    if (a < b) std::rotate(a, a + 1, b + 1);
    else std::rotate(b, a, a + 1);
    settings_dirty_ = true; drawer_glide_.valid = false;
    dashboardEnsureVisible();
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::dashboardPress(int source, bool down, uint64_t now) {
    if (!down) {
        if (dashboard_press_source_ != source) return false;
        dashboardPollHold(now);
        const bool resize = !dashboard_grabbed_ && dashboardEditing();
        const int tile = dashboard_pressed_tile_;
        dashboardCancelPress();
        if (resize) dashboardActivate(tile);
        return true;
    }
    if (!dashboardEditing() || dashboard_tile_ < 0) return false;
    if (!dashboard_press_source_) {
        dashboard_press_source_ = source; dashboard_pressed_tile_ = dashboard_tile_;
        dashboard_pressed_at_ = now;
    }
    return true;
}

void Launcher::dashboardPollHold(uint64_t now) {
    if (dashboard_press_source_ && dashboardEditing() && !dashboard_grabbed_ && now - dashboard_pressed_at_ >= 450) {
        dashboard_grabbed_ = true; audio_.navigate();
        invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// Coordinates are logical pixels in the active window (launcher or game overlay).
void Launcher::dashboardPointerDown(float x, float y) {
    const auto view = drawerViewport();
    const auto layout = dashboardLayout();
    const float drawer_left = view.width - friends_layout::drawer_width;
    const int tile = layout.hit(drawer_left, x, y, dashboard_scroll_, view.height);
    if (tile == board::no_hit) return;
    if (tile >= 0) {
        const auto r = layout.tile(tile, drawer_left, dashboard_scroll_);
        if (dashboardEditing() && !dashboard_press_source_ && board::Layout::hideBadge(r).contains(x, y)) {
            dashboard_tile_ = tile; dashboardToggleHidden(); return;
        }
        const auto* item = layout.find(tile);
        if (!dashboardEditing() && tile == static_cast<int>(board::Tile::media) && item && item->size == widgets::Size::wide && (music_.active || media_.active))
            for (int i = 0; i < 3; ++i) if (board::Layout::mediaButton(r, i).contains(x, y)) {
                dashboard_tile_ = tile;
                mediaCommand(i == 0 ? media_session::Command::previous : i == 1 ? media_session::Command::play_pause : media_session::Command::next);
                return;
            }
    }
    if (dashboard_press_source_ && dashboard_press_source_ != 3) dashboardCancelPress();
    dashboard_tile_ = tile;
    if (dashboardPress(3, true, GetTickCount64())) {
        dashboard_pointer_release_ = true;
        dashboard_pointer_x_ = x; dashboard_pointer_y_ = y;
        SetCapture(frameWindow());
    } else dashboardActivate(tile);
}

void Launcher::dashboardPointerMove(float x, float y) {
    if (dashboard_press_source_ != 3 || !dashboardEditing()) return;
    if (std::hypot(x - dashboard_pointer_x_, y - dashboard_pointer_y_) > 7) dashboard_grabbed_ = true;
    if (!dashboard_grabbed_) return;
    const auto view = drawerViewport();
    // Mouse movement near either edge scrolls the grid, including off-screen targets.
    const auto layout = dashboardLayout();
    if (y < board::grid_top + 16) dashboard_scroll_ -= 14;
    else if (y > view.height - 36) dashboard_scroll_ += 14;
    dashboard_scroll_ = std::clamp(dashboard_scroll_, 0.0f, layout.maxScroll(view.height));
    const int hit = layout.hit(view.width - friends_layout::drawer_width, x, y, dashboard_scroll_, view.height);
    // Require fresh movement after reflow; a stationary pointer must not shuffle back.
    if (std::hypot(x - dashboard_pointer_x_, y - dashboard_pointer_y_) > 7 && hit >= 0 && hit != dashboard_tile_) {
        dashboardReorder(hit); dashboard_pointer_x_ = x; dashboard_pointer_y_ = y;
    }
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}
