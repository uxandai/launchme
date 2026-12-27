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
enum class Section { game, widgets, music, power, screenshots, audio, network, controllers, friends, settings, leave };
struct Item { Section section = Section::widgets; std::wstring title; wchar_t icon = 0; int badge = 0; };
inline bool atFoot(Section section) { return section == Section::settings || section == Section::leave; }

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

// Przełącz grę beside the panel: a row of cards with each game's last frame, the chosen one in the middle.
struct Recent {
    float width = 1088, height = 900; // The room left of the panel.
    int count = 0;
    float cardWidth() const { return std::min({width * 0.68f, 860.0f, (height - 330) * 16.0f / 9.0f}); }
    Rect card(int index, float chosen) const {
        const float offset = static_cast<float>(index) - chosen, near_by = std::clamp(1 - std::abs(offset), 0.0f, 1.0f);
        const float scale = 0.86f + 0.14f * near_by, w = cardWidth() * scale, h = w * 9.0f / 16.0f;
        const float cx = width * 0.5f + offset * (cardWidth() * 0.93f + 34), cy = height * 0.47f;
        return {cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f};
    }
    static constexpr float button_width = 330, button_height = 54, button_gap = 12;
    Rect button(int which) const { // 0: Wróć do gry; 1: Zamknij grę. Under the chosen card, one over the other: Left and Right go between the cards.
        const auto c = card(0, 0);
        const float x = (width - button_width) * 0.5f, y = c.bottom + 30 + static_cast<float>(which) * (button_height + button_gap);
        return {x, y, x + button_width, y + button_height};
    }
};
}
