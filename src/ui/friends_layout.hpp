#pragma once

#include "../friends/steam_friends.hpp"
#include "../model/widget_layout.hpp"

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace friends_layout {
// Right drawer: the dashboard (clock + tiles) and, inside it, the list of friends.
constexpr float drawer_width = 440.0f;
// The desktop window's Znajomi page: drawn at the window's scale times this, as the docked Profil.
constexpr float docked_scale = 0.86f;
constexpr float section_height = 44.0f;
constexpr float row_height = 80.0f;
constexpr float row_padding = 5.0f;
// In game, available, unavailable, and those whose network gives no status.
constexpr int groups = 4;
inline int group(const FriendInfo& person) {
    return !person.game.empty() ? 0 : person.status > 0 ? 1 : person.status == 0 ? 2 : 3;
}

// `tabs`: friends of more than one network, so a row of tabs stands above the list and pushes it down.
constexpr float tabs_push = 28.0f;
// Where the scrolled rows disappear under the header.
constexpr float listTop(bool tabs) { return tabs ? 104 + tabs_push : 104; }

inline float rowTop(const std::vector<FriendInfo>& people, size_t index, bool tabs = false) {
    float y = listTop(tabs) + 11;
    for (int category = 0; category < groups; ++category) {
        size_t count = 0;
        for (const auto& person : people) if (group(person) == category) ++count;
        if (!count) continue;
        y += section_height;
        for (size_t i = 0; i < people.size(); ++i) {
            if (group(people[i]) != category) continue;
            if (i == index) return y;
            y += row_height;
        }
    }
    return y;
}

inline float bottom(const std::vector<FriendInfo>& people, bool tabs = false) { return rowTop(people, people.size(), tabs); }

inline std::optional<size_t> hit(const std::vector<FriendInfo>& people, float y, bool tabs = false) {
    for (size_t i = 0; i < people.size(); ++i) {
        const float top = rowTop(people, i, tabs);
        if (y >= top + row_padding && y < top + row_height - row_padding) return i;
    }
    return std::nullopt;
}

struct Rect {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// Dołącz at the end of the row at `top` of a friend whose game can be joined.
inline Rect joinButton(float drawer_left, float top) { return {drawer_left + drawer_width - 117, top + 24, drawer_left + drawer_width - 29, top + 56}; }

// Back button left of the list title (same shape as the grid screens' back button).
// page: the desktop window's Znajomi page, whose Back is the docked Profil's (a 48 px square, the title beside it).
inline Rect listBack(float drawer_left, bool page = false) {
    // The page's: where Szczegóły has its Back (12 px in, 10 px down, 36 px at the window's size).
    return page ? Rect{drawer_left + 14, 12, drawer_left + 56, 54} : Rect{drawer_left + 24, 38, drawer_left + 60, 74};
}

// The networks' tabs under the title, equal in width.
inline Rect tab(float drawer_left, int index, int count) {
    const float width = (drawer_width - 48) / static_cast<float>(std::max(1, count)), left = drawer_left + 24 + width * static_cast<float>(index);
    return {left, 84, left + width, 120};
}
inline int tabHit(float drawer_left, int count, float x, float y) {
    for (int i = 0; i < count; ++i) if (tab(drawer_left, i, count).contains(x, y)) return i;
    return -1;
}
// A network whose friends only its own client shows: the button that opens the client.
inline Rect clientButton(float drawer_left) { return {drawer_left + 26, 232, drawer_left + 286, 280}; }

// Dashboard: clock header, then a 2-column grid of tiles in Tile order.
namespace dashboard {
// profile: the player's page (src/app/profile.cpp), a wide tile under the others by default.
// cpu: Wydajność (processor, graphics card and the game's FPS in one widget, id "perf"); gpu keeps its
// index for older code but is never offered. media: the system's media session (SMTC / MPRIS).
// battery (Zasilanie) and network (Sieć): offered when the computer has them (Launcher::powerWidgetOffered).
// game (the one in play, at the top while there is one) capture (a screenshot of it) and clip (its last 30 seconds, while they are recorded): Launcher::dashboardLayout.
enum class Tile { steam, discord, cpu, gpu, profile, media, downloads, controllers, audio, battery, network, game, capture, clip, browser };
constexpr int tile_count = 15;
constexpr int columns = 2;
constexpr float margin = 24.0f, gap = 14.0f;
constexpr float grid_top = 172.0f;
constexpr float tile_width = (drawer_width - 2 * margin - gap) / columns;
// "Kafel" tiles are squares: two icons side by side and two above each other fill one exactly, so
// icons are squares too and every tile keeps the same gap and the drawer's margin.
constexpr float tile_height = tile_width;

inline Rect tile(float drawer_left, int index) {
    const float left = drawer_left + margin + (index % columns) * (tile_width + gap);
    const float top = grid_top + (index / columns) * (tile_height + gap);
    return {left, top, left + tile_width, top + tile_height};
}

inline int hit(float drawer_left, float x, float y, int count = tile_count) {
    for (int i = 0; i < count; ++i) if (tile(drawer_left, i).contains(x, y)) return i;
    return -1;
}

// D-pad/arrow movement in the grid; stops at the edges (no wrapping).
inline int move(int index, int horizontal, int vertical, int count = tile_count) {
    const int rows = (count + columns - 1) / columns;
    const int column = std::clamp(index % columns + horizontal, 0, columns - 1);
    const int row = std::clamp(index / columns + vertical, 0, rows - 1);
    return std::min(row * columns + column, count - 1);
}

// The toolbar over the tiles, left to right: Zasilanie (the power menu), Ustawienia, Powiadomienia, then the
// organizing switch (over a game only Zasilanie and the switch). Under the tiles: quick switches (Pokaż
// niezainstalowane, Pokaż ukryte) and Dostosuj wygląd, not over a game nor while organizing.
constexpr int reorganize = -1, no_hit = -2, power = -3, settings = -4, notifications = -5,
              quick_installed = -6, quick_hidden = -7, quick_customize = -8;
constexpr int lowest = quick_customize; // Every source below it is nothing.
inline bool toolbar(int source) { return source == reorganize || source == power || source == settings || source == notifications; }
inline bool quick(int source) { return source <= quick_installed && source >= quick_customize; }
inline Rect organizeButton(float left = 0) { return {left + drawer_width - margin - 44, 40, left + drawer_width - margin, 84}; }
// The n-th button left of the organizing switch.
inline Rect toolbarButton(int n, float left = 0) {
    const float right = left + drawer_width - margin - 54.0f * static_cast<float>(n);
    return {right - 44, 40, right, 84};
}
inline Rect powerButton(float left = 0, bool full = false) { return toolbarButton(full ? 3 : 1, left); }
constexpr float quick_row_height = 54.0f, quick_row_gap = 8.0f, quick_caption = 34.0f;
constexpr float inactive_caption = 40.0f;
// Room kept under the last widget or switch: the button hints bar stands over the drawer's foot.
constexpr float bottom_room = 96.0f;
struct Item {
    std::string id;
    int source = 0;
    widgets::Size size = widgets::Size::square;
    Rect box;
    bool hidden = false; // In Nieaktywne (only laid out while organizing), drawn as an icon.
};
// Four half-columns/half-rows: icons occupy one cell, existing tiles 2x2,
// horizontal tiles 4x2. A forward-only first-fit keeps visual reading order.
struct Layout {
    std::vector<Item> items;  // The shown widgets first, then (organizing) the hidden ones.
    std::vector<Item> extras; // The quick switches under the tiles (source quick_*).
    float bottom = grid_top;
    float inactive_top = 0;   // Organizing with hidden widgets: the "Nieaktywne" caption's top.
    float quick_top = 0;      // The quick switches' caption top (0: none).
    bool full = true, editing = false;
    Layout() = default;
    // full: the launcher's own drawer (not over a game): the whole toolbar and the quick switches.
    Layout(const std::vector<std::string>& available, const std::vector<widgets::Preference>& saved, bool full_drawer = true, bool organizing = false)
        : full(full_drawer), editing(organizing) {
        std::vector<Item> shown, hidden;
        const auto add = [&](const std::string& id, widgets::Size size, bool off) {
            if (id.empty()) return; // A slot not offered here (the profile over a game).
            const auto found = std::find(available.begin(), available.end(), id);
            const auto known = [&](const auto& list) { return std::any_of(list.begin(), list.end(), [&](const auto& i) { return i.id == id; }); };
            if (found == available.end() || known(shown) || known(hidden)) return;
            Item item{id, static_cast<int>(found - available.begin()), off ? widgets::Size::icon : size, {}, off};
            (off ? hidden : shown).push_back(std::move(item));
        };
        for (const auto& p : saved) add(p.id, p.size, p.hidden);
        for (const auto& id : available) add(id, defaultSize(id), false);
        place(shown, grid_top);
        items = std::move(shown);
        if (editing) {
            inactive_top = bottom + 18;
            const float start = inactive_top + inactive_caption;
            bottom = start;
            if (!hidden.empty()) {
                place(hidden, start);
                items.insert(items.end(), hidden.begin(), hidden.end());
            } else {
                bottom = start + 58; // Drop zone so a grabbed widget can be moved down to hide it.
            }
        }
        if (full && !editing) {
            quick_top = bottom + 22;
            float y = quick_top + quick_caption;
            for (const int source : {quick_installed, quick_hidden, quick_customize}) {
                extras.push_back({{}, source, widgets::Size::wide, {margin, y, drawer_width - margin, y + quick_row_height}});
                y += quick_row_height + quick_row_gap;
            }
            bottom = y - quick_row_gap;
        }
    }
    // Organizing: the "−" / "+" in a widget's corner (to Nieaktywne and back).
    static Rect hideBadge(const Rect& box) { return {box.right - 30, box.top + 6, box.right - 6, box.top + 30}; }
    // A long Multimedia tile: previous (0), play/pause (1), next (2) in its top right corner.
    static Rect mediaButton(const Rect& box, int index) {
        const float right = box.right - 20 - 40.0f * static_cast<float>(2 - index);
        return {right - 34, box.top + 18, right, box.top + 52};
    }
    // Gra over a game: what is done to it at once (Zrzut ekranu, Klip, Wstrzymaj), in its tile's top right corner.
    static Rect gameButton(const Rect& box, int index, int count) {
        const bool wide = box.right - box.left > tile_width * 1.5f;
        const float size = wide ? 46.0f : 34.0f, between = wide ? 10.0f : 6.0f, inset = wide ? 16.0f : 12.0f;
        const float right = box.right - inset - (size + between) * static_cast<float>(count - 1 - index);
        return {right - size, box.top + inset, right, box.top + inset + size};
    }
    // A widget added after the layout was saved: the long ones as tiles, the small readings as icons.
    static widgets::Size defaultSize(const std::string& id) {
        if (id == "media" || id == "game") return widgets::Size::wide;
        if (id == "downloads" || id == "controllers" || id == "audio" || id == "battery" || id == "network" || id == "capture" || id == "clip" || id == "browser") return widgets::Size::icon;
        return widgets::Size::square;
    }
    std::vector<int> toolbarOrder() const {
        if (editing) return {reorganize};
        if (full) return {power, settings, notifications, reorganize};
        return {power, reorganize};
    }
    Rect button(int source, float left = 0) const {
        if (source == reorganize) return organizeButton(left);
        if (!full) return source == power ? toolbarButton(1, left) : Rect{};
        if (source == notifications) return toolbarButton(1, left);
        if (source == settings) return toolbarButton(2, left);
        if (source == power) return toolbarButton(3, left);
        return {};
    }
    Rect tile(int source, float left = 0, float scroll = 0) const {
        if (toolbar(source)) return button(source, left);
        for (const auto* list : {&items, &extras})
            for (const auto& i : *list) if (i.source == source)
                return {left + i.box.left, i.box.top - scroll, left + i.box.right, i.box.bottom - scroll};
        return {};
    }
    const Item* find(int source) const {
        for (const auto& i : items) if (i.source == source) return &i;
        return nullptr;
    }
    float maxScroll(float height) const { return std::max(0.0f, bottom - height + bottom_room); }
    int hit(float left, float x, float y, float scroll, float height) const {
        for (const int source : {reorganize, power, settings, notifications})
            if (const auto r = button(source, left); r.right > r.left && r.contains(x, y)) return source;
        if (y < grid_top - 8 || y >= height - 12) return no_hit;
        for (const auto* list : {&items, &extras})
            for (const auto& i : *list) if (tile(i.source, left, scroll).contains(x, y)) return i.source;
        return no_hit;
    }
    int move(int source, int horizontal, int vertical) const {
        const auto order = toolbarOrder();
        if (toolbar(source)) {
            if (vertical > 0) return !items.empty() ? items.front().source : !extras.empty() ? extras.front().source : source;
            if (horizontal) {
                auto at = std::find(order.begin(), order.end(), source);
                if (at == order.end()) return order.back();
                const auto index = std::clamp(static_cast<int>(at - order.begin()) + horizontal, 0, static_cast<int>(order.size()) - 1);
                return order[static_cast<size_t>(index)];
            }
            return source;
        }
        const auto from = tile(source);
        const float fx = (from.left + from.right) / 2, fy = (from.top + from.bottom) / 2;
        float best = std::numeric_limits<float>::max();
        int next = source;
        for (const auto* list : {&items, &extras})
            for (const auto& i : *list) {
                if (i.source == source) continue;
                const auto& r = i.box;
                const float dx = (r.left + r.right) / 2 - fx, dy = (r.top + r.bottom) / 2 - fy;
                if ((horizontal && dx * horizontal <= 1) || (vertical && dy * vertical <= 1)) continue;
                const bool overlap = horizontal ? r.top < from.bottom - 1 && r.bottom > from.top + 1
                                                : r.left < from.right - 1 && r.right > from.left + 1;
                if (horizontal && !overlap) continue; // Horizontal never teleports diagonally to another row.
                float score = 0;
                if (horizontal) {
                    const float gap_x = std::max(0.0f, horizontal > 0 ? r.left - from.right : from.left - r.right);
                    score = gap_x + std::abs(dy) * 0.5f;
                } else {
                    const float gap_y = std::max(0.0f, vertical > 0 ? r.top - from.bottom : from.top - r.bottom);
                    score = (overlap ? 0.0f : 10000.0f) + gap_y * 4.0f + std::abs(dy) * 0.5f + std::abs(dx) * 0.6f;
                }
                if (score < best) { best = score; next = i.source; }
            }
        if (next != source || vertical >= 0) return next;
        // Up from the top row: the toolbar button above it.
        int above = order.front();
        float closest = std::numeric_limits<float>::max();
        for (const int b : order) {
            const auto r = button(b);
            const float d = std::abs((r.left + r.right) / 2 - fx);
            if (d < closest) { closest = d; above = b; }
        }
        return above;
    }
private:
    float place(std::vector<Item>& list, float top) {
        constexpr float cw = (tile_width - gap) / 2, ch = (tile_height - gap) / 2;
        std::vector<bool> occupied(list.size() * 16 + 16);
        size_t cursor = 0;
        for (auto& item : list) {
            const int w = item.size == widgets::Size::wide ? 4 : item.size == widgets::Size::square ? 2 : 1;
            const int h = item.size == widgets::Size::icon ? 1 : 2;
            for (;; ++cursor) {
                if (cursor % 4 + w > 4) continue;
                bool free = true;
                for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (occupied[cursor + y * 4 + x]) free = false;
                if (free) break;
            }
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) occupied[cursor + y * 4 + x] = true;
            const float x = margin + static_cast<float>(cursor % 4) * (cw + gap);
            const float y = top + static_cast<float>(cursor / 4) * (ch + gap);
            item.box = {x, y, x + w * (cw + gap) - gap, y + h * (ch + gap) - gap};
            bottom = std::max(bottom, item.box.bottom);
            cursor += w;
        }
        return bottom;
    }
};
} // namespace dashboard
} // namespace friends_layout
