#pragma once
#include "settings_view.hpp"
#include "../model/game.hpp"
#include <algorithm>
#include <string>
#include <vector>

// Katalog (library_view::View::catalog): the collections, stores and consoles as one compact list on the left, the
// shown one's games as Siatka's grid beside it. Shared by src/app/library_catalog.cpp, its renderer and the pointer.
namespace catalog_layout {
enum class Kind { category, source, console };
struct Entry {
    Kind kind = Kind::category;
    std::string id;         // A home row's or collection's id (empty: Wszystkie gry), a store's slug, a console's name.
    std::wstring title;
    size_t count = 0;
    std::wstring heading;   // The section it opens: Kolekcje, Sklepy, Emulacja.
    wchar_t icon = 0;
    std::string brand;      // The store's or console's mark instead of the icon.
    GameSource source = GameSource::steam;
};
constexpr float left = 40, width = 296, top = 112, row = 46, row_gap = 2, heading = 44, bottom_margin = 60;
constexpr float inset = left + width - 12; // Where the grid's own canvas starts (it keeps its margin).
inline float gridWidth(float view_width) { return std::max(420.0f, view_width - inset); }
struct Layout {
    float height;
    const std::vector<Entry>& entries;
    float bottom() const { return height - bottom_margin; }
    // An entry's place in the list's own space.
    float offset(int index) const {
        float y = 0;
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
            if (!entries[static_cast<size_t>(i)].heading.empty()) y += heading;
            if (i == index) return y;
            y += row + row_gap;
        }
        return y;
    }
    // Between two entries, for the gliding pill.
    float offset(float index) const {
        const float at = std::clamp(index, 0.0f, std::max(0.0f, static_cast<float>(entries.size()) - 1));
        const int below = static_cast<int>(at), above = std::min(below + 1, static_cast<int>(entries.size()) - 1);
        return offset(below) + (offset(above) - offset(below)) * (at - static_cast<float>(below));
    }
    float length() const { return offset(static_cast<int>(entries.size())); }
    float maxScroll() const { return std::max(0.0f, length() - (bottom() - top)); }
    settings_ui::Rect box(int index, float scroll) const {
        const float y = top + offset(index) - scroll;
        return {left, y, left + width, y + row};
    }
    // The scroll that keeps `index` in view, with a row of what is above and below it.
    float reveal(int index, float scroll) const {
        const float y = offset(index), room = bottom() - top, ahead = row + row_gap;
        if (y - ahead - heading < scroll) scroll = y - ahead - heading;
        if (y + row + ahead > scroll + room) scroll = y + row + ahead - room;
        return std::clamp(scroll, 0.0f, maxScroll());
    }
    int hit(float x, float y, float scroll) const {
        if (x < left || x >= left + width || y < top || y >= bottom()) return -1;
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) if (box(i, scroll).contains(x, y)) return i;
        return -1;
    }
    bool over(float x, float y) const { return x < left + width + 14 && y >= top - 10 && y < bottom() + 20; }
};
}
