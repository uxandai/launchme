#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace carousel {
inline int distance(size_t index, size_t selected, size_t count) {
    (void)count;
    return static_cast<int>(index) - static_cast<int>(selected);
}

// Selected tile width relative to a compact tile: 2x for squares (280x280), 1.4x for 2:3 posters
// (196x294) at 100%. `scale` (AppSettings::shelves_size) scales only the compact tiles while
// keeping the focused tile at its resting size, reducing disproportion when tiles are enlarged.
inline float selectedFactor(bool posters, float scale = 1.0f) {
    return (posters ? 1.4f : 2.0f) / std::max(0.5f, scale);
}

// `scale`: the tiles' size setting (AppSettings::shelves_size).
inline float smallSize(size_t count, float width, bool fixed_row, float scale = 1, float selected_mult = 2.0f) {
    constexpr float inset = 72.0f, gap = 12.0f;
    if (!fixed_row || !count) return 140.0f * scale;
    return std::min(140.0f * scale, (width - 2 * inset - (count - 1) * gap) /
                            (static_cast<float>(count - 1) + selected_mult));
}

// Ostatnio grane as one fixed line: up to its usual 10 tiles (8 games, Wszystkie, and Muzyka), or more while
// they keep that row's size; past it the row scrolls instead of every tile shrinking.
inline constexpr size_t fixed_row_cards = 10;
inline bool fitsFixedRow(size_t count, float width, float scale = 1, float selected_mult = 2.0f) {
    // Large tiles: as soon as they would shrink the row scrolls, the setting asked for their size.
    if (scale > 1.001f) return smallSize(count, width, true, scale, selected_mult) >= 140.0f * scale - 0.5f;
    return count <= fixed_row_cards || smallSize(count, width, true, scale, selected_mult) >= smallSize(fixed_row_cards, width, true, scale, selected_mult) - 0.5f;
}

inline float left(size_t index, size_t selected, size_t count, float width, bool fixed_row, float scale = 1, float selected_mult = 2.0f) {
    constexpr float inset = 72.0f, gap = 12.0f;
    const float compact_size = smallSize(count, width, fixed_row, scale, selected_mult);
    const float extra = (selected_mult - 1.0f) * compact_size;
    if (fixed_row)
        return inset + static_cast<float>(index) * (compact_size + gap) +
               (index > selected ? extra : 0);
    const int offset = distance(index, selected, count);
    if (offset == 0) return inset;
    if (offset > 0) return inset + selected_mult * compact_size + gap + (offset - 1) * (compact_size + gap);
    return inset - compact_size - gap + (offset + 1) * (compact_size + gap);
}

// One past the last card of a scrolling row that starts on screen (`width` wide, from its
// left edge): every card the row shows, however wide the screen.
inline size_t visibleEnd(size_t selected, size_t count, float width, float scale = 1, float selected_mult = 2.0f) {
    size_t end = selected + 1;
    while (end < count && left(end, selected, count, width, false, scale, selected_mult) < width) ++end;
    return std::min(end, count);
}

inline float bottom(float height) { return height - 86.0f; }
// The row raised by `lift` percent of the screen (AppSettings::shelves_lift), never so high that the focused
// tile (`tile` high) takes the place of the game's logo above it.
inline constexpr float highest = 290.0f;
inline float bottom(float height, int lift, float tile) {
    return bottom(height) - std::clamp(height * static_cast<float>(lift) / 100.0f, 0.0f, std::max(0.0f, bottom(height) - tile - highest));
}

// "Wygląd Steam": Ostatnio grane as one row of tiles of the same height (the card's size), the first
// a wide capsule in Steam's 460x215 proportions when it is a game, the rest 2:3 posters. The focused
// tile keeps its size; a long row scrolls just far enough to keep it on screen.
namespace steam_row {
inline constexpr float height = 220.0f, wide_aspect = 460.0f / 215.0f, poster_aspect = 2.0f / 3.0f, inset = 72.0f, gap = 12.0f;
inline float aspect(size_t index, bool wide_first) { return index == 0 && wide_first ? wide_aspect : poster_aspect; }
inline float rawLeft(size_t index, bool wide_first, float scale = 1) {
    const float poster = height * scale * poster_aspect + gap;
    if (!wide_first) return inset + static_cast<float>(index) * poster;
    return index == 0 ? inset : inset + height * scale * wide_aspect + gap + static_cast<float>(index - 1) * poster;
}
inline float left(size_t index, size_t selected, bool wide_first, float width, float scale = 1) {
    const float shift = std::max(0.0f, rawLeft(selected, wide_first, scale) + height * scale * aspect(selected, wide_first) + inset - width);
    return rawLeft(index, wide_first, scale) - shift;
}
} // namespace steam_row
} // namespace carousel
