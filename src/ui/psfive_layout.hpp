#pragma once

#include "settings_view.hpp"

#include <algorithm>
#include <cstddef>

// Geometry of the PSfive home layout (src/app/psfive.cpp, src/ui/psfive_renderer.cpp), measured on
// the PS5 home screen (1920 x 1080 scaled to the 1600 x 900 viewport): the top bar (tabs on the
// left; Menu and the clock on the right), then one row of square tiles over the focused
// game's full-screen background. The focused tile is larger, framed and pinned one and a half small
// tiles from the left edge (the earlier tiles show there, the last half cut by the edge); the logo,
// buttons and the details sheet share that margin. Its name (and platform badge) starts where the
// next tile starts, under the small ones. Low on the left the game's logo over "Graj" and "…".
// With the focus on the buttons the hub rises (`hub`, 0..1): the row leaves upwards, the focused
// cover and its name settle small in the top left corner, the top bar fades, the logo and buttons
// move up and the details sheet peeks from the bottom. Tile sizes follow the size setting (`scale`,
// 80 / 100 / 120% of a base enlarged by 30%). Shared by animation targets, hit testing and drawing.
namespace psfive_layout {
constexpr float tile = 114.4f, focus_tile = 182; // All three settings: 30% larger than the original 88 / 140.
constexpr float gap = 7.5f;                  // Between two small tiles.
constexpr float focus_gap = 12;              // Between the focused tile and its neighbours (its frame sits there).
constexpr float frame_gap = 2.5f, frame_width = 2.6f; // The focus frame around the tile, with a dark gap.
constexpr float top_center = 52;             // The top bar's line: tabs, icons and the clock.
constexpr float row_top = 105;
constexpr size_t row_games = 12; // Games in a row before its "Wszystkie" tile.
constexpr float badge_height = 28;
constexpr int action_count = 2; // "Graj", "…"; after them what a plugin says of the game (Backlog: Gram), as wide as its words.
constexpr float button_height = 59, play_width = 278, more_width = 59, button_gap = 14;
constexpr float bottom_margin = 145; // Under the buttons.
constexpr float quick_lift = 0;      // The buttons sit clear of the quick bar: nothing has to rise.
// The hub (focus on "Graj" / "…"): the logo and buttons rise by hub_lift, the details sheet's top
// stands hub_peek over the bottom edge, the cover settles at the corner (left = tabs_left).
constexpr float hub_lift = 130, hub_peek = 196;
constexpr float corner_top = 24, corner_size = 60;
constexpr float row_leave = 300; // How far the row moves up as it leaves.
// The logo's box at most (≤ 40% of the screen width), its bottom logo_gap over the buttons.
constexpr float logo_width = 420, logo_height = 150, logo_gap = 56;
// Top bar. Tabs from the left margin; right to left the clock (a reserved box, right-aligned
// text), then Menu and Widgets. Three categories and an optional overflow tab on the left.
constexpr float tabs_left = 77, tab_gap = 48;
constexpr size_t visible_tabs = 3, visible_icon_tabs = 6; // The second: at most, with icons for names.
// Beside the clock, as on the PS5: Szukaj, Centrum powiadomień and Ustawienia.
enum TopItem { top_search, top_notifications, top_settings };
constexpr int top_count = 3;
// The clock's box fits a 12-hour "12:00 PM" (#3), right-aligned, so a 24-hour "14:05" sits at its end.
constexpr float bar_margin = 72, clock_width = 150, clock_gap = 40, icon_radius = 26, icon_step = 70;

inline float sizeScale(int percent) { return std::clamp(percent, 70, 130) / 100.0f; }

// The launcher starting on PSfive (as a PS5 boots to its home): an empty screen, then the row slides
// in from the right, small, one tile after another; once it is in place the first tile grows to its
// focused size (the row moving aside for it) and the top bar, logo and buttons fade in. About 1.7 s.
// Seconds since the row's cards arrived (Launcher::arrived_).
namespace intro {
constexpr float lead = 0.25f;    // Nothing but the background.
constexpr float stagger = 0.07f; // Between two tiles' starts; the tiles past `staggered` start together.
constexpr int staggered = 9;
constexpr float slide = 0.6f;    // One tile's way in.
constexpr float grow_at = 1.2f, grow = 0.5f;
constexpr float end = grow_at + grow;
inline float smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); }
// 0..1 of the way in for the tile `offset` places after the first (ease-out: fast, then settling).
inline float slideIn(float seconds, int offset) {
    const float t = std::clamp((seconds - lead - stagger * std::min(std::max(offset, 0), staggered)) / slide, 0.0f, 1.0f);
    const float u = 1 - t;
    return 1 - u * u * u * u;
}
// The first tile's growth (a soft back-out: a little past its size, then back).
inline float growth(float seconds) {
    const float t = std::clamp((seconds - grow_at) / grow, 0.0f, 1.0f);
    if (t <= 0) return 0;
    const float u = t - 1, overshoot = 0.55f;
    return 1 + (overshoot + 1) * u * u * u + overshoot * u * u;
}
// The top bar, the name, the logo and the buttons.
inline float chrome(float seconds) { return smooth((seconds - (grow_at - 0.2f)) / 0.6f); }
}
inline float tileSize(bool focused, float scale = 1) { return (focused ? focus_tile : tile) * scale; }
// One and a half small tiles show before the focused one (the second half cut by the screen's edge).
// The logo and buttons align with it.
inline float anchorX(float scale = 1) { return (1.5f * tile + gap + focus_gap) * scale; }
// The focused tile's left for the `selected`-th tile: the first stays at the tabs' margin, the
// next ones follow the row until the tile reaches anchorX.
inline float rowAnchor(size_t selected, float scale = 1) {
    if (selected == 0) return tabs_left;
    return std::min(anchorX(scale), tabs_left + (focus_gap + tile + static_cast<float>(selected - 1) * (tile + gap)) * scale);
}
inline float rowClipLeft() { return -4 * tile; } // Nothing clipped: the tiles leave past the screen's edge.
// Offset from the focused tile: 0 at the anchor, the next ones after the large tile.
inline float tileLeft(int offset, float scale = 1, float anchor = -1) {
    if (anchor < 0) anchor = anchorX(scale);
    if (offset == 0) return anchor;
    if (offset > 0) return anchor + (focus_tile + focus_gap + (offset - 1) * (tile + gap)) * scale;
    return anchor - (focus_gap + tile) * scale + (offset + 1) * (tile + gap) * scale;
}
// Badge and name: where the next tile starts, centred in the band under the small tiles.
inline float labelCenter(float scale = 1) { return row_top + (tile + (focus_tile - tile) * 0.5f) * scale; }
inline float labelLeft(float scale = 1) { return tileLeft(1, scale); }
// One and a half tiles before the focused one.
constexpr int visible_before = 2;
inline int visibleAfter(float width, float scale = 1) {
    return std::max(1, static_cast<int>((width - tileLeft(1, scale)) / ((tile + gap) * scale)) + 2);
}
// When tiles are scaled above 100%, shift the logo, summary and buttons downward slightly so the
// logo keeps generous breathing room below the taller tile row (while staying clear of bottom hints).
inline float scaleDrop(float scale, float raise = 0) {
    const float hub = std::clamp(raise / std::max(1.0f, hub_lift), 0.0f, 1.0f);
    return std::max(0.0f, scale - 1.0f) * 150.0f * (1.0f - hub);
}
// At rest; `lift` (0..1, the quick bar's progress) raises them by quick_lift, `raise` (pixels: the
// hub and the details scrolled in) on top of it.
inline float buttonsTop(float height, float lift = 0, float raise = 0, float scale = 1) { return height - bottom_margin - button_height - quick_lift * lift - raise + scaleDrop(scale, raise); }
inline settings_ui::Rect action(int index, float height, float scale = 1, float lift = 0, float raise = 0, float pill = 0) {
    const float top = buttonsTop(height, lift, raise, scale), left = anchorX(scale);
    if (index <= 0) return {left, top, left + play_width, top + button_height};
    const float more = left + play_width + button_gap;
    if (index >= action_count) return {more + more_width + button_gap, top, more + more_width + button_gap + pill, top + button_height};
    return {more, top, more + more_width, top + button_height};
}
inline int hitAction(float x, float y, float height, float scale = 1, float raise = 0, float pill = 0) {
    for (int i = 0; i < action_count + (pill > 0 ? 1 : 0); ++i) if (action(i, height, scale, 0, raise, pill).contains(x, y)) return i;
    return -1;
}
// Krótki opis: two lines between the logo and the buttons; the logo stands summary_space higher.
constexpr float summary_space = 100, summary_width = 760;
inline float logoBottom(float height, float lift = 0, float raise = 0, bool summary = false, float scale = 1) {
    return buttonsTop(height, lift, raise, scale) - logo_gap - (summary ? summary_space : 0);
}
inline float summaryTop(float height, float lift = 0, float raise = 0, float scale = 1) { return logoBottom(height, lift, raise, true, scale) + 30; }
// The hub's progress as drawn: Launcher moves it on critically damped springs (a soft start, a
// quick middle, a settle without overshoot; a reversal mid-way keeps its speed); this only clamps it.
// Two of them: `hub` lifts the logo and buttons and raises the details' peek; `corner`, quicker,
// takes the cover and its name to the corner, sends the row away and fades the top bar.
inline float hubEase(float hub) { return std::clamp(hub, 0.0f, 1.0f); }
constexpr float hub_omega = 17.0f;    // ~0.35 s.
constexpr float corner_omega = 26.0f; // ~0.22 s.
// The platform badge beside the name leaves first as the cover moves to the corner.
inline float hubBadge(float hub) { return std::clamp(1.0f - 2.5f * hub, 0.0f, 1.0f); }
// The top bar fades quickly as the hub rises (and returns as quickly after it).
inline float hubBar(float hub) { return std::clamp(1.0f - 3.0f * hub, 0.0f, 1.0f); }
inline settings_ui::Rect corner() { return {tabs_left, corner_top, tabs_left + corner_size, corner_top + corner_size}; }
inline settings_ui::Rect clock(float width) { return {width - bar_margin - clock_width, top_center - 22, width - bar_margin, top_center + 22}; }
// A top bar icon's circle; without the clock the icons move into its place.
inline settings_ui::Rect topItem(int index, float width, bool with_clock) {
    const float menu = with_clock ? width - bar_margin - clock_width - clock_gap : width - bar_margin - icon_radius;
    const float cx = menu - static_cast<float>(top_count - 1 - index) * icon_step;
    return {cx - icon_radius, top_center - icon_radius, cx + icon_radius, top_center + icon_radius};
}
inline int hitTop(float x, float y, float width, bool with_clock) {
    for (int i = 0; i < top_count; ++i) if (topItem(i, width, with_clock).contains(x, y)) return i;
    return -1;
}

// The category overflow opens below "Więcej...", using the same geometry for drawing,
// scrolling and pointer input. Row indices are category indices (the first three are tabs).
struct MoreMenu {
    static constexpr float row_height = 52, padding = 14, menu_width = 350;
    settings_ui::Rect panel;
    size_t count, first; // `first`: the first category in the list (the tabs before it are in the bar).
    MoreMenu(float width, float height, size_t categories, float anchor, size_t first_category = visible_tabs)
        : count(categories > first_category ? categories - first_category : 0), first(first_category) {
        const float left = std::clamp(anchor, 24.0f, std::max(24.0f, width - menu_width - 24));
        const float top = top_center + 34;
        // Clear of the button hints along the bottom edge (Wybierz / Zamknij while it is open).
        panel = {left, top, left + menu_width, top + 2 * padding + std::min(static_cast<float>(count) * row_height, std::max(row_height, height - top - 72))};
    }
    float top() const { return panel.top + padding; }
    float bottom() const { return panel.bottom - padding; }
    float maxScroll() const { return std::max(0.0f, static_cast<float>(count) * row_height - (bottom() - top())); }
    float rowTop(int category, float scroll) const { return top() + (category - static_cast<int>(first)) * row_height - scroll; }
    settings_ui::Rect revealed(float progress) const {
        const float t = std::clamp(progress, 0.0f, 1.0f), eased = t * t * (3 - 2 * t);
        const float inset = 12 * (1 - eased);
        return {panel.left + inset, panel.top, panel.right - inset,
                panel.top + 2 * padding + (panel.bottom - panel.top - 2 * padding) * eased};
    }
    int hit(float x, float y, float scroll, float progress = 1) const {
        const auto visible = revealed(progress);
        if (!visible.contains(x, y) || y < top() || y >= visible.bottom - padding) return -1;
        const int row = static_cast<int>((y - top() + scroll) / row_height);
        return row >= 0 && row < static_cast<int>(count) ? row + static_cast<int>(first) : -1;
    }
};
} // namespace psfive_layout
