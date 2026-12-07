#pragma once

#include "settings_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

// Geometry of the Glassy home layout (src/app/glassy.cpp, src/ui/glassy_renderer.cpp):
// - Far-left vertical frosted-glass icon rail (Netflix-style, reached via Left from the game list),
//   grouped into three sections: Library (Search, All games, Add game, Downloads), Customize &
//   Settings (Notifications, Customize look, Settings), and System (Power, bottom-anchored).
// - Left column: LB/RB category switcher + clean uniform game list (cover + title only).
// - Center column: fixed-size poster/cover showcase (identical frame for every game) + 2x2 metrics.
// - Right column: pure logo / trailer card above a Details-inspired metadata + description + actions card.
// - Bottom-left pill (aligned with the bottom-right input hints): clock + miniature music visualizer.
namespace glassy_layout {
using settings_ui::Rect;

constexpr float rail_left = 20.0f;
constexpr float rail_width = 58.0f;
constexpr float rail_gap = 16.0f;
constexpr float margin_right = 26.0f;
constexpr float margin_top = 24.0f;
constexpr float margin_bottom = 70.0f; // Clear air above bottom hints & bottom-left clock pill.
constexpr float gap = 18.0f;
constexpr float radius = 20.0f;

// Far-left vertical icon rail, ordered top to bottom in 3 visual sections, plus the bottom-left
// Clock + Visualizer pill reachable by pressing Down past Power:
// [0..3] Library, [4..6] View & Settings, [7] Power (bottom of rail), [8] Clock / Visualizer pill.
enum TopItem {
    top_search,
    top_library,
    top_add,
    top_downloads,
    top_notifications,
    top_customize,
    top_settings,
    top_power,
    top_clock,
    top_count
};

constexpr float rail_btn_size = 40.0f;
constexpr float rail_btn_gap = 10.0f;
constexpr float rail_section_gap = 24.0f;

// Right-bottom panel action buttons.
enum ActionItem { action_play, action_details, action_more, action_count };

// Uniform game list rows (standard compact TV rows, or Large Tiles with ~2x covers & 2-line titles).
inline constexpr float rowHeight(bool large = false) { return large ? 112.0f : 68.0f; }
inline constexpr float rowGap(bool large = false) { return large ? 8.0f : 6.0f; }
inline constexpr float rowStep(bool large = false) { return rowHeight(large) + rowGap(large); }
inline constexpr float thumbSize(bool large = false) { return large ? 92.0f : 50.0f; }

inline Rect clockPillRect(float /*width*/, float height, float pill_w = 152.0f) {
    constexpr float cy_from_bottom = 34.0f;
    constexpr float pill_h = 38.0f;
    const float cy = height - cy_from_bottom;
    return {rail_left, cy - pill_h * 0.5f, rail_left + pill_w, cy + pill_h * 0.5f};
}

// Right-top panel header shortcut pills (Glance, Companion).
enum WidgetChip { chip_glance, chip_companion };

constexpr size_t recent_games = 24;

inline Rect railPanel(float /*width*/, float height) {
    return {rail_left, margin_top, rail_left + rail_width, height - margin_bottom};
}

inline Rect topItem(int index, float width, float height) {
    if (index == top_clock) return clockPillRect(width, height);
    const auto rail = railPanel(width, height);
    const float x = rail.left + (rail_width - rail_btn_size) * 0.5f;
    if (index == top_power) {
        const float bottom = rail.bottom - 16.0f;
        return {x, bottom - rail_btn_size, x + rail_btn_size, bottom};
    }
    float y = rail.top + 16.0f;
    if (index <= top_downloads) {
        y += static_cast<float>(index) * (rail_btn_size + rail_btn_gap);
    } else {
        // Section 2 below divider after top_downloads.
        y += 4.0f * rail_btn_size + 3.0f * rail_btn_gap + rail_section_gap +
             static_cast<float>(index - top_notifications) * (rail_btn_size + rail_btn_gap);
    }
    return {x, y, x + rail_btn_size, y + rail_btn_size};
}

inline float railDivider1Y(float width, float height) {
    const auto last_s1 = topItem(top_downloads, width, height);
    const auto first_s2 = topItem(top_notifications, width, height);
    return (last_s1.bottom + first_s2.top) * 0.5f;
}

inline float railDivider2Y(float width, float height) {
    const auto power = topItem(top_power, width, height);
    return power.top - 12.0f;
}

inline int hitTop(float x, float y, float width, float height, bool clock_pill_visible = true) {
    const int limit = clock_pill_visible ? top_count : top_clock;
    for (int i = 0; i < limit; ++i)
        if (topItem(i, width, height).contains(x, y)) return i;
    return -1;
}

inline Rect leftPanel(float width, float height) {
    const float start_x = rail_left + rail_width + rail_gap;
    const float usable = std::max(300.0f, width - start_x - margin_right - 2 * gap);
    const float w = std::round(usable * 0.330f);
    return {start_x, margin_top, start_x + w, height - margin_bottom};
}

inline Rect centerPanel(float width, float height) {
    const auto left = leftPanel(width, height);
    const float start_x = rail_left + rail_width + rail_gap;
    const float usable = std::max(300.0f, width - start_x - margin_right - 2 * gap);
    const float w = std::round(usable * 0.285f);
    return {left.right + gap, margin_top, left.right + gap + w, height - margin_bottom};
}

inline Rect rightTopPanel(float width, float height) {
    const auto center = centerPanel(width, height);
    const float usable_h = std::max(240.0f, height - margin_top - margin_bottom - gap);
    const float top_h = std::round(usable_h * 0.345f);
    return {center.right + gap, margin_top, width - margin_right, margin_top + top_h};
}

inline Rect rightBottomPanel(float width, float height) {
    const auto rt = rightTopPanel(width, height);
    return {rt.left, rt.bottom + gap, rt.right, height - margin_bottom};
}

inline Rect categoryHeader(float width, float height) {
    const auto left = leftPanel(width, height);
    return {left.left + 16.0f, left.top + 14.0f, left.right - 16.0f, left.top + 66.0f};
}

inline Rect categoryPrev(float width, float height) {
    const auto h = categoryHeader(width, height);
    return {h.left, h.top + 8.0f, h.left + 56.0f, h.bottom - 8.0f};
}

inline Rect categoryNext(float width, float height) {
    const auto h = categoryHeader(width, height);
    return {h.right - 96.0f, h.top + 8.0f, h.right - 36.0f, h.bottom - 8.0f};
}

inline Rect listRect(float width, float height) {
    const auto left = leftPanel(width, height);
    return {left.left + 12.0f, left.top + 78.0f, left.right - 12.0f, left.bottom - 14.0f};
}

inline float maxListScroll(size_t count, float width, float height, bool large = false) {
    const auto list = listRect(width, height);
    const float content = count ? static_cast<float>(count) * rowStep(large) - rowGap(large) : 0.0f;
    return std::max(0.0f, content - (list.bottom - list.top));
}

inline Rect rowRect(size_t index, float scroll, float width, float height, bool large = false) {
    const auto list = listRect(width, height);
    const float y = list.top + static_cast<float>(index) * rowStep(large) - scroll;
    return {list.left + 2.0f, y, list.right - 10.0f, y + rowHeight(large)};
}

inline int hitRow(float x, float y, size_t count, float scroll, float width, float height, bool large = false) {
    const auto list = listRect(width, height);
    if (!list.contains(x, y)) return -1;
    const float rel = y - list.top + scroll;
    if (rel < 0) return -1;
    const float step = rowStep(large);
    const size_t idx = static_cast<size_t>(rel / step);
    const float in_row = rel - static_cast<float>(idx) * step;
    if (idx < count && in_row <= rowHeight(large)) return static_cast<int>(idx);
    return -1;
}

inline Rect actionRect(int index, float width, float height, bool is_game) {
    const auto rb = rightBottomPanel(width, height);
    constexpr float btn_h = 54.0f;
    constexpr float pad_x = 22.0f;
    constexpr float btn_gap = 12.0f;
    const float bottom = rb.bottom - 20.0f;
    const float top = bottom - btn_h;
    const float inner_w = rb.right - rb.left - 2 * pad_x;
    if (!is_game) {
        if (index == 0) return {rb.left + pad_x, top, rb.right - pad_x, bottom};
        return {};
    }
    const float more_w = btn_h;
    const float rest = std::max(140.0f, inner_w - more_w - 2 * btn_gap);
    const float play_w = std::round(rest * 0.54f);
    const float details_w = rest - play_w;
    if (index == action_play) return {rb.left + pad_x, top, rb.left + pad_x + play_w, bottom};
    if (index == action_details) {
        const float l = rb.left + pad_x + play_w + btn_gap;
        return {l, top, l + details_w, bottom};
    }
    if (index == action_more) return {rb.right - pad_x - more_w, top, rb.right - pad_x, bottom};
    return {};
}

inline int hitAction(float x, float y, float width, float height, bool is_game) {
    const int count = is_game ? action_count : 1;
    for (int i = 0; i < count; ++i)
        if (actionRect(i, width, height, is_game).contains(x, y)) return i;
    return -1;
}

inline Rect widgetChip(int which, float width, float height, bool glance_shown, bool companion_shown) {
    const auto rt = rightTopPanel(width, height);
    constexpr float h = 26.0f, w_glance = 82.0f, w_companion = 104.0f, chip_gap = 8.0f;
    float x = rt.left + 16.0f;
    const float y = rt.top + 14.0f;
    if (which == chip_glance) {
        if (!glance_shown) return {};
        return {x, y, x + w_glance, y + h};
    }
    if (which == chip_companion) {
        if (!companion_shown) return {};
        if (glance_shown) x += w_glance + chip_gap;
        return {x, y, x + w_companion, y + h};
    }
    return {};
}

inline Rect descriptionRect(float width, float height) {
    const auto rb = rightBottomPanel(width, height);
    return {rb.left + 22.0f, rb.top + 96.0f, rb.right - 22.0f, rb.bottom - 94.0f};
}

} // namespace glassy_layout
