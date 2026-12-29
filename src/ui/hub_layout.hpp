#pragma once
// The Blades home (AppSettings::HomeLayout::blades). Every category is a blade: the open one is the page, the ones
// before it stand at its left as upright tabs with a bulging edge, the ones after it at its right. The home blade is in
// the middle and has the recent games, the focused one unfolded into its picture, and the places' tiles under them, from
// the same edge. What is on a page stands in its middle as one block; the space around it stays empty. At its
// left are grids of games, or of consoles, stores and collections, whose tiles open a further blade; at its right pages of
// tiles: friends, the player, the settings. Pure geometry, shared by the launcher
// (src/app/hub.cpp), the renderer (hub_renderer.cpp) and the tests.
#include "places.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace blade_layout {
using places::Rect;
enum class Shape { classic, arc, straight };
constexpr float strip = 48, bulge = 18;
constexpr int most = 3; // Tabs at each side of the page; the further blades wait off the screen.

// How far a blade's edge leans towards the page at a height: out in the middle, back at both ends.
inline float lean(float y, float height, Shape shape = Shape::classic) {
    if (shape == Shape::straight) return 0.0f;
    const float at = std::clamp(y / std::max(1.0f, height), 0.0f, 1.0f);
    if (shape == Shape::arc) return bulge * std::sin(3.14159265358979323846f * at);
    const auto smooth = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); };
    return bulge * (smooth((at - 0.13f) / 0.13f) - smooth((at - 0.72f) / 0.13f));
}

struct Layout {
    float width = 1600, height = 900;
    int count = 1, current = 0;
    Shape shape = Shape::classic;
    int room() const { return width < 1400 ? most - 1 : most; }
    int before() const { return std::min(current, room()); }
    int after() const { return std::min(std::max(0, count - 1 - current), room()); }
    bool shown(int index) const { return index >= current - before() && index <= current + after() && index != current; }
    float edgeOut() const { return shape == Shape::straight ? 0.0f : bulge; }
    // Where the straight part of a blade's edge stands: its right edge for the ones at the left, its left for the others.
    float base(int index) const {
        if (index < current) return strip * static_cast<float>(before() - (current - index) + 1);
        if (index > current) return width - strip * static_cast<float>(after() - (index - current) + 1);
        return width;
    }
    int hit(float x, float y) const {
        if (y < 0 || y > height) return -1;
        const float out = lean(y, height, shape);
        for (int i = current - before(); i < current; ++i) if (x < base(i) + out) return i;
        for (int i = current + after(); i > current; --i) if (x > base(i) - out) return i;
        return -1;
    }
    float left() const { return before() ? strip * static_cast<float>(before()) + edgeOut() + 36 : 72.0f; }
    float right() const { return after() ? strip * static_cast<float>(after()) + edgeOut() + 36 : 72.0f; }
};
}

namespace hub_layout {
using places::Rect;
enum class Kind { games_and_places, posters, tiles, board }; // board: places' tiles alone, over the whole page.
enum class Art { posters, squares, landscape };
struct Layout {
    float width = 1600, height = 900;
    float left = 72, right = 72;  // Kept free at the sides for the blades.
    Kind kind = Kind::games_and_places;
    Art art = Art::posters;
    size_t count = 0; // Of the places' tiles (games_and_places, board) or of the cards (posters, tiles).
    static constexpr float head = 128; // Under the title.
    static constexpr float gap = 18, foot = 92; // foot: the button hints.
    float room() const { return std::max(1.0f, width - left - right); }
    float bottom() const { return height - foot; }
    // The page's block in the middle of what the title and the hints leave.
    float top() const { return head + std::max(0.0f, (bottom() - 10 - head - blockHeight()) * (kind == Kind::games_and_places ? 0.42f : 0.5f)); }
    float blockHeight() const {
        if (kind == Kind::games_and_places) return rowHeight() + (count ? under + tilesHeight() : 0.0f);
        if (kind == Kind::board) return tilesHeight();
        return static_cast<float>(rows()) * rowStep() - (rowStep() - cellHeight()) + (kind == Kind::tiles ? name : 0.0f);
    }

    // ---- The row of games ----
    float rowHeight() const {
        if (art == Art::landscape) return std::clamp((bottom() - head) * 0.36f, 180.0f, 280.0f);
        return std::clamp((bottom() - head) * 0.45f, 190.0f, 400.0f);
    }
    float posterAspect() const { return art == Art::squares ? 1.0f : art == Art::landscape ? 16.0f / 9.0f : 2.0f / 3.0f; }
    float poster() const { return rowHeight() * posterAspect(); }
    float wide() const {
        if (art == Art::landscape) return std::min(room() * 0.5f, poster() * 1.12f);
        return std::max(poster() * 1.15f, std::min(rowHeight() * 1.5f, room() * 0.5f));
    }
    // The focused card stands at the left; the ones before it have gone under the edge.
    void row(size_t index, size_t selected, float& x, float& y, float& size, float& aspect) const {
        const float step = poster() + gap;
        size = rowHeight();
        y = top();
        aspect = (index == selected ? wide() : poster()) / size;
        x = index <= selected ? left - static_cast<float>(selected - index) * step : left + wide() + gap + static_cast<float>(index - selected - 1) * step;
    }
    // The tiles are all one size, never stretched to fill a row.
    static constexpr int place_rows = 2, board_columns = 4, board_rows = 3;
    static constexpr float under = 40; // Between the games and the tiles.
    int placeColumns() const {
        if (kind == Kind::board) return board_columns;
        const int most = room() < 1250 ? 5 : 6, tiles = static_cast<int>(count);
        return tiles <= most ? most : (tiles + 1) / 2; // Two rows of about as many.
    }
    float tileWidth() const {
        const float across = static_cast<float>(kind == Kind::board ? board_columns : room() < 1250 ? 5 : 6);
        return std::min(kind == Kind::board ? 272.0f : 204.0f, (room() - gap * (across - 1)) / across);
    }
    int tileRows() const { return static_cast<int>((count + static_cast<size_t>(placeColumns()) - 1) / static_cast<size_t>(placeColumns())); }
    float tileHeight() const {
        const float free = kind == Kind::board ? bottom() - 10 - head : bottom() - 10 - head - rowHeight() - under, rows = static_cast<float>(std::max(1, tileRows()));
        return std::min(tileWidth() * 0.68f, (free - gap * (rows - 1)) / rows);
    }
    float tilesHeight() const { return static_cast<float>(tileRows()) * (tileHeight() + gap) - gap; }
    places::Grid grid() const {
        const int across = placeColumns();
        if (kind == Kind::games_and_places) return {left, top() + rowHeight() + under, tileWidth(), tileHeight(), gap, across};
        const float block = static_cast<float>(std::min(across, static_cast<int>(count))) * (tileWidth() + gap) - gap;
        return {left + (room() - block) * 0.5f, top(), tileWidth(), tileHeight(), gap, across};
    }

    // ---- The grids ----
    static constexpr float name = 34; // Under a tile: its name.
    int rows() const { const auto across = static_cast<size_t>(columns()); return static_cast<int>((std::max<size_t>(count, 1) + across - 1) / across); }
    int columns() const {
        const float target = kind == Kind::tiles ? 178.0f : art == Art::landscape ? 340.0f : art == Art::squares ? 188.0f : 172.0f;
        return std::max(2, static_cast<int>((room() + gap) / (target + gap)));
    }
    float cellWidth() const { return (room() - gap * static_cast<float>(columns() - 1)) / static_cast<float>(columns()); }
    float cellHeight() const {
        if (kind == Kind::tiles || art == Art::squares) return cellWidth();
        if (art == Art::landscape) return cellWidth() * 9.0f / 16.0f;
        return cellWidth() * 1.5f;
    }
    float rowStep() const { return cellHeight() + (kind == Kind::tiles ? name + 14 : gap + 4); }
    // The focused row in the middle, as far as the ends allow.
    float scroll(size_t selected) const {
        const float at = static_cast<float>(selected / static_cast<size_t>(columns())), view = bottom() - head;
        return std::clamp(at * rowStep() - (view - cellHeight()) * 0.5f, 0.0f, std::max(0.0f, static_cast<float>(rows()) * rowStep() - view));
    }
    void cell(size_t index, float scrolled, float& x, float& y, float& size, float& aspect) const {
        const auto across = static_cast<size_t>(columns());
        const float row = static_cast<float>(std::min(across, std::max<size_t>(count, 1))) * (cellWidth() + gap) - gap; // One row that is not full: in the middle.
        x = left + (room() - row) * 0.5f + static_cast<float>(index % across) * (cellWidth() + gap);
        y = top() + static_cast<float>(index / across) * rowStep() - scrolled;
        size = cellHeight();
        aspect = cellWidth() / size;
    }
};
}
