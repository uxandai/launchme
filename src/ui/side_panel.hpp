#pragma once
// The side panel (Pasek i widżety → Razem w panelu): the right drawer with a rail of icons at its outer edge, one
// for each section, in place of the bottom bar. LB/RB change the section. Over a game the first section is the game:
// going back to it, closing it, its frame rate, and beside the panel the other games as large cards (recentApps).
#include "friends_layout.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace side_panel {
using friends_layout::Rect;
enum class Section { home, game, widgets, music, power, screenshots, audio, network, controllers, friends, discord, settings, leave };
struct Item { Section section = Section::widgets; std::wstring title; wchar_t icon = 0; int badge = 0; const char* mark = nullptr; }; // mark: an app's own, in place of the icon.
inline bool atFoot(Section section) { return section == Section::settings || section == Section::leave; }
inline bool isAction(Section section) { return section == Section::home || atFoot(section); }

constexpr float rail_width = 76, cell = 52, step = 62, head = 62;
constexpr float shortcuts_room = 104; // What the square shortcuts over the widgets push them down by.
constexpr Rect shortcut(float drawer_left, int index, int count) {
    const float inner = friends_layout::drawer_width - 2 * friends_layout::dashboard::margin, w = (inner - 10 * static_cast<float>(count - 1)) / static_cast<float>(std::max(1, count));
    const float x = drawer_left + friends_layout::dashboard::margin + static_cast<float>(index) * (w + 10);
    return {x, friends_layout::dashboard::grid_top - 8.0f, x + w, friends_layout::dashboard::grid_top + 84.0f};
}
constexpr float width(bool rail) { return friends_layout::drawer_width + (rail ? rail_width : 0); }
// Where the drawer's content starts, `progress` of the way in.
constexpr float left(float screen, bool rail, float progress = 1) { return screen - width(rail) * progress; }

struct Rail {
    const std::vector<Item>& items;
    float left = 0, height = 900; // Of the rail itself.
    Rect item(int index) const {
        int above = 0, below = 0;
        for (int i = 0; i < static_cast<int>(items.size()); ++i) if (atFoot(items[static_cast<size_t>(i)].section)) ++(i < index ? above : below);
        const float x = left + (rail_width - cell) * 0.5f;
        const float free = height - head - 28 - 12, needed = step * static_cast<float>(items.size());
        const float pitch = std::min(step, step * free / std::max(1.0f, needed));
        const bool foot = index >= 0 && index < static_cast<int>(items.size()) && atFoot(items[static_cast<size_t>(index)].section);
        const float y = foot ? height - 28 - pitch * static_cast<float>(below) : head + pitch * static_cast<float>(index - above);
        return {x, y, x + cell, y + std::min(cell, pitch - 6)};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < static_cast<int>(items.size()); ++i) if (item(i).contains(x, y)) return i;
        return -1;
    }
};

// Przełącz grę beside the panel: the running and suspended games one under another, each with its last frame and its
// name. A press goes to the chosen one; held, it asks whether to close it.
struct Recent {
    float width = 1088, height = 900; // The room left of the panel.
    int count = 0;
    static constexpr float row_height = 164, gap = 14, head = 48, foot = 96, inset = 12;
    float rowWidth() const { return std::min(width - 80, 820.0f); }
    Rect card(int index, float chosen) const {
        const float pitch = row_height + gap, total = pitch * static_cast<float>(count) - gap, room = height - head - foot;
        const float top = total <= room ? head + (room - total) * 0.5f : head - std::clamp(chosen * pitch + (row_height - room) * 0.5f, 0.0f, total - room);
        const float x = (width - rowWidth()) * 0.5f, y = top + static_cast<float>(index) * pitch;
        return {x, y, x + rowWidth(), y + row_height};
    }
    static Rect picture(const Rect& card) { // The game's last frame.
        const float h = row_height - 2 * inset, w = std::min(h * 16.0f / 9.0f, (card.right - card.left) * 0.42f);
        return {card.left + inset, card.top + inset, card.left + inset + w, card.bottom - inset};
    }
};
}
