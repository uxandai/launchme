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
    float progress = -1; // 0..1: a bar at the foot.
    int badge = 0;       // How many new things wait there.
    uint64_t person = 0; // Id::person: the friend, whose picture stands in the icon's place.
    FriendNetwork network = FriendNetwork::steam;
    int category = -1;   // Id::settings_category: which one.
    std::string key;     // Id::game: which one. Id::profile: the picture's name.
    bool sameAs(const Tile& other) const { return id == other.id && person == other.person && category == other.category && key == other.key; }
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> pictures; // One fills the tile; more stand side by side at its right.
};

// Tiles of one size, side by side in as many rows as they need.
struct Grid {
    float left = 0, top = 0, cell_width = 200, cell_height = 140, gap = 18;
    int columns = 6;
    std::vector<Rect> cells(size_t count) const {
        std::vector<Rect> result;
        for (size_t i = 0; i < count; ++i) {
            const auto across = static_cast<size_t>(std::max(1, columns));
            const float x = left + static_cast<float>(i % across) * (cell_width + gap), y = top + static_cast<float>(i / across) * (cell_height + gap);
            result.push_back({x, y, x + cell_width, y + cell_height});
        }
        return result;
    }
};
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
