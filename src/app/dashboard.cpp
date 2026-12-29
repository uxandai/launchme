#include "launcher.hpp"
#include "../platform/hud_look.hpp"
#include <cmath>

namespace board = friends_layout::dashboard;

board::Layout Launcher::dashboardLayout() const {
    // Indexed like board::Tile, then the plugins' widgets and the FPS reading's old slot (FPS gry is part of
    // Wydajność, "perf", now: its index stays reserved, empty). Over a game the profile (a whole page) is not
    // offered: its slot stays, empty, so the plugins' indices do not move.
    const bool overlay = gameOverlayOpen();
    const bool profile = !overlay;
    const bool editing = dashboardEditing();
    std::vector<std::string> ids{"steam", "discord", "perf", "", profile ? "profile" : "", panelCombined() ? "" : "media", "downloads", "controllers", "audio",
                                 powerWidgetOffered() ? "battery" : "", networkWidgetOffered() ? "network" : "",
                                 // The side panel has the game's own section.
                                 !panelCombined() && !panelGameKey().empty() ? "game" : "",
                                 overlay_target_ && profileAllows(profiles::Action::screenshots) ? "capture" : "",
                                 overlay_target_ && clipReady() ? "clip" : "",
                                 webOffered() ? "browser" : ""};
    for (const auto& w : plugin_widgets_) ids.push_back(w.plugin + "/" + w.item.id);
    if (hud::measured(settings_)) ids.push_back("");
    auto saved = settings_.widget_layout;
    // Its own tile has the screenshot and the clip as buttons; their widgets are there for who placed them.
    const bool tools = !dashboardGameTools().empty();
    if (tools)
        for (auto& id : ids)
            if ((id == "capture" || id == "clip") && std::none_of(saved.begin(), saved.end(), [&](const auto& p) { return p.id == id && !p.hidden; })) id.clear();
    // The side panel has sections and shortcuts for these: there as widgets only for who placed them.
    if (panelCombined())
        for (auto& id : ids)
            if ((id == "downloads" || id == "controllers" || id == "audio") && std::none_of(saved.begin(), saved.end(), [&](const auto& p) { return p.id == id; })) {
                if (editing) saved.push_back({id, widgets::Size::icon, true}); else id.clear();
            }
    // The browser: a widget only for who placed it (here, or in Ustawienia → Integracje i AI).
    for (auto& id : ids)
        if (id == "browser" && std::none_of(saved.begin(), saved.end(), [](const auto& p) { return p.id == "browser"; })) {
            if (editing) saved.push_back({id, widgets::Size::icon, true}); else id.clear();
        }
    const auto placedAlready = [&](std::string_view id) { return std::any_of(saved.begin(), saved.end(), [&](const auto& p) { return p.id == id; }); };
    // Zasilanie stands beside Wydajność, where a tile's room is free, until the widgets are arranged by hand.
    if (powerWidgetOffered() && !placedAlready("battery") && !placedAlready("perf"))
        for (const char* id : {"steam", "discord", "perf", "battery"}) if (!placedAlready(id)) saved.push_back({id, widgets::Size::square});
    // What belongs to the game in play comes first, until it is placed by hand: its tile, then a row of icons that
    // starts with the screenshot, where the tile has no button for it.
    const auto offered = [&](std::string_view id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    std::vector<widgets::Preference> first;
    if (offered("game") && !placedAlready("game")) first.push_back({"game", widgets::Size::wide});
    if (tools ? !placedAlready("game") : offered("capture") && !placedAlready("capture")) {
        size_t row = first.size() + 4;
        if (!tools) first.push_back({"capture", widgets::Size::icon});
        if (offered("clip") && !placedAlready("clip")) first.push_back({"clip", widgets::Size::icon});
        for (const auto& p : saved) if (first.size() < row && offered(p.id) && !p.hidden && p.size == widgets::Size::icon) first.push_back(p);
        for (const auto& id : ids)
            if (first.size() < row && !id.empty() && id != "game" && id != "capture" && id != "clip" && !placedAlready(id) && board::Layout::defaultSize(id) == widgets::Size::icon) first.push_back({id, widgets::Size::icon});
    }
    saved.insert(saved.begin(), first.begin(), first.end()); // What stands twice counts the first time.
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

std::vector<drawer_page::Id> Launcher::dashboardGameTools() const {
    std::vector<drawer_page::Id> tools;
    if (!overlay_target_ || panelCombined()) return tools;
    const auto& saved = settings_.widget_layout;
    const auto own = std::find_if(saved.begin(), saved.end(), [](const auto& p) { return p.id == "game"; });
    if (own != saved.end() && (own->hidden || own->size == widgets::Size::icon)) return tools;
    if (profileAllows(profiles::Action::screenshots)) tools.push_back(drawer_page::Id::capture);
    if (clipReady()) tools.push_back(drawer_page::Id::clip);
    if (const auto session = game_sessions_.find(overlay_target_->key); settings_.quick_resume && session != game_sessions_.end() && !session->second.frozen())
        tools.push_back(drawer_page::Id::suspend);
    tools.push_back(drawer_page::Id::close);
    return tools;
}

int Launcher::dashboardGameToolAt(float x, float y) const {
    const auto layout = dashboardLayout();
    constexpr int game = static_cast<int>(board::Tile::game);
    if (dashboardEditing() || !layout.find(game)) return -1;
    const float push = panelShortcuts().empty() ? 0.0f : side_panel::shortcuts_room;
    const auto box = layout.tile(game, panelContents(), dashboard_scroll_);
    const int count = static_cast<int>(dashboardGameTools().size());
    for (int i = 0; i < count; ++i) if (board::Layout::gameButton(box, i, count).contains(x, y - push)) return i;
    return -1;
}

void Launcher::dashboardGameTool(drawer_page::Id tool) {
    if (tool == drawer_page::Id::close && drawer_page_asked_ != tool) { // What was not saved is lost: asked first.
        drawer_page_asked_ = tool; audio_.context();
        invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    drawer_page_asked_ = drawer_page::Id::note;
    if (tool == drawer_page::Id::close) closeOverlayGame();
    else if (tool == drawer_page::Id::capture) overlayShot(); // The panel goes first: it would be in the picture.
    else if (tool == drawer_page::Id::clip) saveClip();
    else if (tool == drawer_page::Id::suspend) suspendOverlayGame();
}

bool Launcher::gameWidgetsPlaced() const {
    const auto layout = dashboardLayout();
    return std::none_of(layout.items.begin(), layout.items.end(), [&](const auto& item) {
        return (item.id == "game" || item.id == "capture" || item.id == "clip") &&
            std::none_of(settings_.widget_layout.begin(), settings_.widget_layout.end(), [&](const auto& p) { return p.id == item.id; });
    });
}

// Gra: a tile as the home's places are, in the game's picture.
void Launcher::gameTile(places::Tile& tile) {
    const auto key = panelGameKey();
    if (key.empty()) return;
    tile.title = libraryGameName(key);
    tile.text = playedText(key);
    tile.icon = 0xE768;
    if (const auto* art = art_.find(key); art && art->hero) tile.pictures = {art->hero};
    else if (const auto game = trackedGame(key); !gameKey(game).empty()) requestArt(game, CoverMessage::Kind::hero);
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
                                   0.0f, layout.maxScroll(dashboardHeight()));
    if (dashboard_scroll_ != before) { noteUserInput(); invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE); }
}

bool Launcher::dashboardEditing() const {
    return dashboard_editing_ && dashboardShown();
}

void Launcher::dashboardEnsureVisible() {
    const auto layout = dashboardLayout();
    const auto r = layout.tile(dashboard_tile_);
    const float height = dashboardHeight();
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
        dropPluginCommand();
        // Preserve unavailable plugins; their positions/sizes survive disable/re-enable.
        const auto layout = dashboardLayout();
        // Bound stale preferences from repeatedly installing different plugins.
        for (auto i = settings_.widget_layout.begin(); settings_.widget_layout.size() > 64 && i != settings_.widget_layout.end();) {
            if (std::none_of(layout.items.begin(), layout.items.end(), [&](const auto& item) { return item.id == i->id; })) i = settings_.widget_layout.erase(i);
            else ++i;
        }
        if (!gameWidgetsPlaced()) { // They came first, with icons drawn up beside them: kept as it is seen.
            std::vector<widgets::Preference> seen;
            for (const auto& item : layout.items) seen.push_back({item.id, item.size, item.hidden});
            for (const auto& p : settings_.widget_layout)
                if (std::none_of(seen.begin(), seen.end(), [&](const auto& one) { return one.id == p.id; })) seen.push_back(p);
            for (auto& one : seen) for (const auto& p : settings_.widget_layout) if (p.id == one.id) one = p;
            settings_.widget_layout = std::move(seen);
        }
        for (const auto& item : layout.items)
            if (std::none_of(settings_.widget_layout.begin(), settings_.widget_layout.end(), [&](const auto& p) { return p.id == item.id; }))
                settings_.widget_layout.push_back({item.id, item.size, item.hidden});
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

bool Launcher::dashboardSetHidden(int source, bool hide) {
    if (!dashboardEditing() || source < 0) return false;
    const auto layout = dashboardLayout();
    const auto* item = layout.find(source);
    if (!item || item->hidden == hide) return false;
    auto& saved = settings_.widget_layout;
    auto found = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == item->id; });
    if (found == saved.end()) { saved.push_back({item->id, item->size}); found = saved.end() - 1; }
    auto preference = *found;
    preference.hidden = hide;
    saved.erase(found);
    if (hide) saved.push_back(preference);
    else {
        const auto first_hidden = std::find_if(saved.begin(), saved.end(), [](const auto& p) { return p.hidden; });
        saved.insert(first_hidden, preference);
    }
    settings_dirty_ = true; drawer_glide_.valid = false;
    dashboardEnsureVisible();
    audio_.navigate(); invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void Launcher::dashboardReorder(int target) {
    if (!dashboardEditing() || target < 0 || target == dashboard_tile_) return;
    const auto layout = dashboardLayout();
    const auto find = [&](int source) { return std::find_if(layout.items.begin(), layout.items.end(), [&](const auto& i) { return i.source == source; }); };
    const auto from = find(dashboard_tile_), to = find(target);
    if (from == layout.items.end() || to == layout.items.end()) return;
    auto& saved = settings_.widget_layout;
    const auto a = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == from->id; });
    const auto b = std::find_if(saved.begin(), saved.end(), [&](const auto& p) { return p.id == to->id; });
    if (a == saved.end() || b == saved.end()) return;
    a->hidden = to->hidden;
    // Insert at the target's position, shifting intervening widgets, not their identities.
    if (a < b) std::rotate(a, a + 1, b + 1);
    else std::rotate(b, a, a + 1);
    settings_dirty_ = true; drawer_glide_.valid = false;
    dashboardEnsureVisible();
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}

bool Launcher::dashboardPress(int source, bool down, uint64_t now) {
    if (panelPress(source, down, now)) return true;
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
    panelPollHold(now);
    if (dashboard_press_source_ && dashboardEditing() && !dashboard_grabbed_ && now - dashboard_pressed_at_ >= 450) {
        dashboard_grabbed_ = true; audio_.navigate();
        invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// Coordinates are logical pixels in the active window (launcher or game overlay).
void Launcher::dashboardPointerDown(float x, float y) {
    const auto view = drawerViewport();
    const auto layout = dashboardLayout();
    const float drawer_left = panelContents(), push = panelShortcuts().empty() ? 0.0f : side_panel::shortcuts_room;
    const int tile = dashboardHit(drawer_left, x, y);
    if (tile == board::no_hit) return;
    if (tile >= 0) {
        const auto r = layout.tile(tile, drawer_left, dashboard_scroll_);
        if (dashboardEditing() && !dashboard_press_source_ && board::Layout::hideBadge(r).contains(x, y - push)) {
            dashboard_tile_ = tile; dashboardToggleHidden(); return;
        }
        const auto* item = layout.find(tile);
        if (!dashboardEditing() && tile == static_cast<int>(board::Tile::media) && item && item->size == widgets::Size::wide && (music_.active || media_.active))
            for (int i = 0; i < 3; ++i) if (board::Layout::mediaButton(r, i).contains(x, y - push)) {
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
    if (!dashboard_press_source_ && dashboardShown() && !power_menu_ && !device_popup_ && !game_switcher_) {
        const int hit = dashboardHit(panelContents(), x, y);
        const int tool = hit == static_cast<int>(board::Tile::game) ? dashboardGameToolAt(x, y) : -1;
        if (hit != board::no_hit && (hit != dashboard_tile_ || tool != dashboard_tool_ || panel_.rail >= 0 || panel_.shortcut >= 0)) {
            panel_.rail = panel_.shortcut = -1;
            dashboard_tile_ = hit;
            if (tool != dashboard_tool_) drawer_page_asked_ = drawer_page::Id::note;
            dashboard_tool_ = tool;
            invalidateGameOverlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (dashboard_press_source_ != 3 || !dashboardEditing()) return;
    if (std::hypot(x - dashboard_pointer_x_, y - dashboard_pointer_y_) > 7) dashboard_grabbed_ = true;
    if (!dashboard_grabbed_) return;
    const auto view = drawerViewport();
    // Mouse movement near either edge scrolls the grid, including off-screen targets.
    const auto layout = dashboardLayout();
    if (y < board::grid_top + 16) dashboard_scroll_ -= 14;
    else if (y > view.height - 36) dashboard_scroll_ += 14;
    dashboard_scroll_ = std::clamp(dashboard_scroll_, 0.0f, layout.maxScroll(dashboardHeight()));
    const int hit = dashboardHit(panelContents(), x, y);
    const float push = panelShortcuts().empty() ? 0.0f : side_panel::shortcuts_room;
    const float grid_y = y - push + dashboard_scroll_;
    const auto* grabbed = layout.find(dashboard_tile_);
    // Require fresh movement after reflow; a stationary pointer must not shuffle back.
    if (std::hypot(x - dashboard_pointer_x_, y - dashboard_pointer_y_) > 7) {
        if (hit >= 0 && hit != dashboard_tile_) {
            dashboardReorder(hit); dashboard_pointer_x_ = x; dashboard_pointer_y_ = y;
        } else if (grabbed && layout.inactive_top > 0) {
            if (!grabbed->hidden && grid_y >= layout.inactive_top) {
                dashboardSetHidden(dashboard_tile_, true); dashboard_pointer_x_ = x; dashboard_pointer_y_ = y;
            } else if (grabbed->hidden && grid_y >= board::grid_top && grid_y < layout.inactive_top - 4) {
                dashboardSetHidden(dashboard_tile_, false); dashboard_pointer_x_ = x; dashboard_pointer_y_ = y;
            }
        }
    }
    invalidateGameOverlay(); InvalidateRect(hwnd_, nullptr, FALSE);
}
