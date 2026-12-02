#pragma once

#include "../model/notification.hpp"
#include "settings_view.hpp"
#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>

namespace notifications_ui {

using settings_ui::Rect;

struct Entry {
    NotificationKind kind = NotificationKind::launch;
    bool achievement = false;
    bool rare = false;
    bool muted_by_dnd = false;
    bool unread = true;
    uint64_t timestamp = 0; // Unix seconds.
    std::wstring title;
    std::wstring subtitle;
    std::wstring time_text;
};

struct State {
    bool open = false;
    bool dnd = false;
    // header_focus: -1 = list item selected, 0 = DND toggle pill, 1 = Clear all button, 2 = Close button.
    int header_focus = -1;
    int selected = 0;
    int hover_row = -1;
    int hover_button = -1; // 0 = DND, 1 = Clear, 2 = Close.
    float scroll = 0;
    std::deque<Entry> items;

    size_t unreadCount() const {
        size_t n = 0;
        for (const auto& item : items) if (item.unread) ++n;
        return n;
    }
};

struct Layout {
    Rect panel;
    Rect list;
    Rect dnd_button;
    Rect clear_button;
    Rect close_button;
    float divider_y = 0.0f;
    float row_height = 76.0f;
    float row_gap = 8.0f;
    float content_height = 0.0f;
    float max_scroll = 0.0f;

    static Layout of(float width, float height, size_t count) {
        Layout l;
        const float pw = std::clamp(width - 96.0f, 480.0f, 760.0f);
        const float ph = std::clamp(height - 96.0f, 380.0f, 700.0f);
        const float px = (width - pw) * 0.5f;
        const float py = (height - ph) * 0.5f;
        l.panel = {px, py, px + pw, py + ph};

        const float pad = 26.0f;
        // Row 1: full-width title + compact Close button on the right (never clips the title).
        l.close_button = {l.panel.right - pad - 34.0f, py + 22.0f, l.panel.right - pad, py + 56.0f};
        // Row 2: action pills cleanly below the title.
        const float bar_y = py + 66.0f;
        const float bar_h = 34.0f;
        l.dnd_button = {l.panel.left + pad, bar_y, l.panel.left + pad + 216.0f, bar_y + bar_h};
        l.clear_button = {l.dnd_button.right + 10.0f, bar_y, l.dnd_button.right + 10.0f + 124.0f, bar_y + bar_h};
        l.divider_y = bar_y + bar_h + 12.0f;

        l.list = {l.panel.left + pad, l.divider_y + 12.0f, l.panel.right - pad, l.panel.bottom - pad};
        if (count > 0) {
            l.content_height = static_cast<float>(count) * l.row_height + static_cast<float>(count - 1) * l.row_gap;
            l.max_scroll = std::max(0.0f, l.content_height - (l.list.bottom - l.list.top));
        }
        return l;
    }

    Rect rowRect(int index, float scroll) const {
        const float y = list.top + static_cast<float>(index) * (row_height + row_gap) - scroll;
        return {list.left, y, list.right, y + row_height};
    }

    int hitButton(float x, float y) const {
        if (dnd_button.contains(x, y)) return 0;
        if (clear_button.contains(x, y)) return 1;
        if (close_button.contains(x, y)) return 2;
        return -1;
    }

    int hitRow(float x, float y, size_t count, float scroll) const {
        if (!list.contains(x, y)) return -1;
        for (int i = 0; i < static_cast<int>(count); ++i)
            if (rowRect(i, scroll).contains(x, y)) return i;
        return -1;
    }
};

} // namespace notifications_ui
