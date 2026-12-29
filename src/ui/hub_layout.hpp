#pragma once
// The Blades home (AppSettings::HomeLayout::blades). Every category is a blade: the open one is the page, the ones
// before it stand at its left as upright tabs with a bulging edge, the ones after it at its right. The home blade is in
// the middle and has the recent games, the focused one unfolded into its picture, and the places' tiles under them. At its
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
    float top = 128;
    static constexpr float gap = 18, foot = 92; // foot: the button hints.
    float room() const { return std::max(1.0f, width - left - right); }
    float bottom() const { return height - foot; }

    // ---- The row of games ----
    float rowHeight() const {
        if (art == Art::landscape) return std::clamp((bottom() - top) * 0.37f, 180.0f, 290.0f);
        return std::clamp((bottom() - top) * 0.47f, 190.0f, 420.0f);
    }
    float posterAspect() const { return art == Art::squares ? 1.0f : art == Art::landscape ? 16.0f / 9.0f : 2.0f / 3.0f; }
    float poster() const { return rowHeight() * posterAspect(); }
    float wide() const {
        if (art == Art::landscape) return std::min(room() * 0.56f, std::max(poster() * 1.28f, rowHeight() * 2.1f));
        return std::max(poster() * 1.15f, std::min(rowHeight() * 16.0f / 9.0f, room() * 0.62f));
    }
    // The focused card stands at the left; the ones before it have gone under the edge.
    void row(size_t index, size_t selected, float& x, float& y, float& size, float& aspect) const {
        const float step = poster() + gap;
        size = rowHeight();
        y = top;
        aspect = (index == selected ? wide() : poster()) / size;
        x = index <= selected ? left - static_cast<float>(selected - index) * step : left + wide() + gap + static_cast<float>(index - selected - 1) * step;
    }
    // Narrower than the row and with more air: the tiles are not a second row of games.
    static constexpr int place_rows = 2, board_columns = 4, board_rows = 3;
    int placeColumns() const { return room() < 1250 ? 4 : 6; }
    places::Grid grid() const {
        if (kind == Kind::board) return {{left, top, width - right, bottom() - 10}, board_columns, board_rows, gap};
        const float inset = std::min(28.0f, room() * 0.02f), under = top + rowHeight() + 52;
        return {{left + inset, under, width - right - inset, bottom() - 10}, placeColumns(), place_rows, 20, true};
    }

    // ---- The grids ----
    static constexpr float name = 34; // Under a tile: its name.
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
    float scroll(size_t count, size_t selected) const {
        const auto across = static_cast<size_t>(columns());
        const float rows = static_cast<float>((count + across - 1) / across), at = static_cast<float>(selected / across), view = bottom() - top;
        return std::clamp(at * rowStep() - (view - cellHeight()) * 0.5f, 0.0f, std::max(0.0f, rows * rowStep() - view));
    }
    void cell(size_t index, float scrolled, float& x, float& y, float& size, float& aspect) const {
        const auto across = static_cast<size_t>(columns());
        x = left + static_cast<float>(index % across) * (cellWidth() + gap);
        y = top + static_cast<float>(index / across) * rowStep() - scrolled;
        size = cellHeight();
        aspect = cellWidth() / size;
    }
};
}
