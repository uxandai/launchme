#pragma once
// Places: the tiles that lead to a part of launchme (Wszystkie gry, Sklepy, Zrzuty ekranu, Glance…), each with a word
// on what is there now. They stand under the recent games of the Blades home and at the top of the side
// panel. Pure geometry and state: the launcher (src/app/places.cpp), the renderer and the tests share it.
#include "settings_view.hpp"
#include "../friends/steam_friends.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace places {
using settings_ui::Rect;
enum class Id { search, library, stores, downloads, screenshots, glance, friends, emulation, platforms, collections, music, profile, achievements, assistant, phone, settings, power, person, game, settings_category, profiles };
// The Blades home's pages of tiles at the right of the games: friends, the player, the settings.
enum class Page { home, friends, profile, settings };
struct Tile {
    Id id = Id::library;
    std::wstring title, text; // text: right under the title, smaller.
    wchar_t icon = 0;
    int columns = 1;
    float progress = -1; // 0..1: a bar at the foot.
    int badge = 0;       // How many new things wait there.
    uint64_t person = 0; // Id::person: the friend, whose picture stands in the icon's place.
    FriendNetwork network = FriendNetwork::steam;
    int category = -1;   // Id::settings_category: which one.
    std::string key;     // Id::game: which one. Id::profile: the picture's name.
    bool sameAs(const Tile& other) const { return id == other.id && person == other.person && category == other.category && key == other.key; }
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> pictures; // One fills the tile; more stand side by side at its right.
};

// Tiles side by side, as many rows as they need; a tile that does not fit starts the next row.
struct Grid {
    Rect area;
    int columns = 6, rows = 2;
    float gap = 14;
    bool centred = false; // Rows that are not full stand in the middle.
    float cellWidth() const { return (area.right - area.left - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns); }
    float cellHeight() const { return (area.bottom - area.top - gap * static_cast<float>(rows - 1)) / static_cast<float>(rows); }
    std::vector<Rect> cells(const std::vector<Tile>& tiles) const {
        std::vector<Rect> result;
        int column = 0, row = 0;
        for (const auto& tile : tiles) {
            const int span = std::clamp(tile.columns, 1, columns);
            if (column + span > columns) { column = 0; ++row; }
            const float left = area.left + static_cast<float>(column) * (cellWidth() + gap), top = area.top + static_cast<float>(row) * (cellHeight() + gap);
            result.push_back({left, top, left + cellWidth() * static_cast<float>(span) + gap * static_cast<float>(span - 1), top + cellHeight()});
            column += span;
        }
        if (centred) for (size_t from = 0; from < result.size();) {
            size_t to = from;
            while (to < result.size() && result[to].top == result[from].top) ++to;
            const float aside = (area.right - result[to - 1].right) * 0.5f;
            for (; from < to; ++from) { result[from].left += aside; result[from].right += aside; }
        }
        return result;
    }
};
inline int rowsOf(const std::vector<Tile>& tiles, int columns) {
    int column = 0, row = 0;
    for (const auto& tile : tiles) {
        const int span = std::clamp(tile.columns, 1, columns);
        if (column + span > columns) { column = 0; ++row; }
        column += span;
    }
    return tiles.empty() ? 0 : row + 1;
}
// Makes tiles wider until every row they take is full, the narrow ones at the end first. Few of them
// (the player hid the others) still take all the rows, so nothing of the page is left empty.
inline void fillRows(std::vector<Tile>& tiles, int columns, int rows) {
    const size_t used = std::min(static_cast<size_t>(rows), tiles.size());
    size_t from = 0;
    for (size_t row = 0; row < used; ++row) {
        int left = 0, width = 0;
        for (size_t i = from; i < tiles.size(); ++i) left += tiles[i].columns;
        const int rows_left = static_cast<int>(used - row);
        // As near to its share of what is left as whole tiles come, and one tile for each row below.
        const int share = rows_left == 1 ? columns : std::clamp((left + rows_left - 1) / rows_left, 1, columns);
        size_t to = from;
        while (to < tiles.size() && tiles.size() - to >= static_cast<size_t>(rows_left) && (to == from || (width + tiles[to].columns <= columns && width + tiles[to].columns - share < share - width))) width += tiles[to++].columns;
        for (; width < columns; ++width) {
            size_t narrow = to - 1;
            for (size_t i = to; i-- > from;) if (tiles[i].columns < tiles[narrow].columns) narrow = i;
            ++tiles[narrow].columns;
        }
        from = to;
    }
}
inline int hit(const std::vector<Rect>& cells, float x, float y) {
    for (size_t i = 0; i < cells.size(); ++i) if (cells[i].contains(x, y)) return static_cast<int>(i);
    return -1;
}
// The tile the focus goes to from `index`; -1: up out of the grid, `index` itself: nothing that way.
inline int move(const std::vector<Rect>& cells, int index, int dx, int dy) {
    if (index < 0 || index >= static_cast<int>(cells.size())) return index;
    const auto& from = cells[static_cast<size_t>(index)];
    const float cx = (from.left + from.right) * 0.5f, cy = (from.top + from.bottom) * 0.5f;
    int best = index;
    float nearest = 1e9f;
    for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
        const auto& to = cells[static_cast<size_t>(i)];
        const float x = (to.left + to.right) * 0.5f - cx, y = (to.top + to.bottom) * 0.5f - cy;
        const bool same_row = std::abs(y) < 4;
        if (dx ? !same_row || x * static_cast<float>(dx) <= 0 : same_row || y * static_cast<float>(dy) <= 0) continue;
        const float distance = std::abs(x) + 4 * std::abs(y);
        if (distance < nearest) { nearest = distance; best = i; }
    }
    return best == index && dy < 0 ? -1 : best;
}
}
