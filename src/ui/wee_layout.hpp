#pragma once
// Wee home layout (src/app/wee.cpp, src/ui/wee_renderer.cpp): a light page of twelve rounded channels
// (four by three), the pages side by side, a curved bar below with a round button at each end and the
// clock above its middle. A channel is a game's wide capsule (its cover when there is none).
#include "settings_view.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wee_layout {
using settings_ui::Rect;

inline constexpr size_t columns = 4, rows = 3, per_page = columns * rows;
inline constexpr size_t recent_games = 4 * per_page - 1; // Four pages with "Wszystkie" last.
inline constexpr float gap = 26;
inline constexpr uint32_t accent = 0x34BEED; // The focus and the bar's line.

inline float gridTop(float height) { return height * 0.06f; }
inline float gridBottom(float height) { return height * 0.655f; }
inline float tileHeight(float width, float height) {
    const float by_height = (gridBottom(height) - gridTop(height) - (rows - 1) * gap) / rows;
    const float by_width = ((width - 240) - (columns - 1) * gap) / columns / 1.75f;
    return std::min(by_height, by_width);
}
inline float tileWidth(float width, float height) { return tileHeight(width, height) * 1.75f; }
inline float gridLeft(float width, float height) { return (width - columns * tileWidth(width, height) - (columns - 1) * gap) * 0.5f; }
inline size_t pageOf(size_t index) { return index / per_page; }
inline size_t pageCount(size_t count) { return std::max<size_t>(1, (count + per_page - 1) / per_page); }
// A slot's rectangle on a page `page_offset` pages to the right of the one shown (fractional while sliding).
inline Rect tile(size_t slot, float page_offset, float width, float height) {
    const float w = tileWidth(width, height), h = tileHeight(width, height);
    const float x = gridLeft(width, height) + static_cast<float>(slot % columns) * (w + gap) + page_offset * width;
    const float y = gridTop(height) + static_cast<float>(slot / columns) * (h + gap);
    return {x, y, x + w, y + h};
}
inline Rect channel(size_t index, float page, float width, float height) {
    return tile(index % per_page, static_cast<float>(pageOf(index)) - page, width, height);
}
inline int hitChannel(float x, float y, size_t count, size_t page, float width, float height) {
    for (size_t slot = 0; slot < per_page; ++slot) {
        const size_t index = page * per_page + slot;
        if (index >= count) break;
        if (tile(slot, 0, width, height).contains(x, y)) return static_cast<int>(index);
    }
    return -1;
}
// The page arrows at the grid's sides (0 the previous page, 1 the next).
inline Rect arrow(int side, float width, float height) {
    const float cy = (gridTop(height) + gridBottom(height)) * 0.5f;
    const float edge = gridLeft(width, height);
    const float cx = side ? width - edge * 0.5f : edge * 0.5f;
    return {cx - 34, cy - 34, cx + 34, cy + 34};
}
// The bar: its top edge at `rise` by the buttons, dipping to `floor` between them.
inline float barRise(float height) { return height * 0.765f; }
inline float barFloor(float height) { return height * 0.83f; }
inline float buttonRadius(float height) { return std::clamp(height * 0.062f, 44.0f, 72.0f); }
inline Rect button(int side, float width, float height) {
    const float r = buttonRadius(height);
    const float cx = side ? width - width * 0.085f : width * 0.085f, cy = height * 0.862f;
    return {cx - r, cy - r, cx + r, cy + r};
}
inline int hitButton(float x, float y, float width, float height) {
    for (int side = 0; side < 2; ++side) {
        const auto b = button(side, width, height);
        const float cx = (b.left + b.right) * 0.5f, cy = (b.top + b.bottom) * 0.5f, r = (b.right - b.left) * 0.5f;
        if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) return side;
    }
    return -1;
}
}
