#pragma once
// Retro home layout (src/app/retro.cpp, src/ui/retro_renderer.cpp): an old computer's screen inside a
// thick border. A header with the category between two arrows and the clock, the games as a list in
// the pixel font (Press Start 2P) on the left, the focused game's poster (pixelated) and a few facts
// on the right, a footer with the counter and a blinking PRESS START. Colours: one of `themes`.
#include "settings_view.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace retro_layout {
using settings_ui::Rect;

inline constexpr size_t recent_games = 24;
inline constexpr float row_height = 54, title_size = 22, small_size = 14, header_size = 20;
inline constexpr float pixel = 4; // One "pixel" of the drawn shapes (cursor, arrows, stepped corners).
inline constexpr float tiny_width = 72; // The poster is redrawn this many pixels wide, then enlarged without smoothing.

struct Theme {
    uint32_t border;    // Outside the frame (the old screens' border).
    uint32_t screen;    // Inside the frame.
    uint32_t ink;       // Text and lines.
    uint32_t dim;       // Secondary text, games not installed.
    uint32_t bar;       // The focused row's fill.
    uint32_t bar_ink;   // The focused row's text.
    uint32_t frame;     // The frame and the dividers.
    bool mono;          // A one-colour display: the poster in two of its tones.
    bool stripes;       // Four colour stripes in the corner.
};
// Fosfor, Bursztyn, Kieszonkowa zieleń, Niebieski BASIC, 8-bit, Tęcza (settings_ui::retro_themes).
inline constexpr std::array<Theme, 6> themes{{
    {0x010603, 0x031009, 0x41FF7A, 0x1A9A45, 0x41FF7A, 0x021208, 0x41FF7A, true, false},
    {0x090500, 0x130B00, 0xFFB43A, 0x9A6400, 0xFFB43A, 0x140C00, 0xFFB43A, true, false},
    {0x8BAC0F, 0x9BBC0F, 0x0F380F, 0x306230, 0x0F380F, 0x9BBC0F, 0x306230, true, false},
    {0x7A6FD0, 0x352879, 0xA9A1F5, 0x7A6FD0, 0xA9A1F5, 0x352879, 0xA9A1F5, false, false},
    {0x000000, 0x050505, 0xFCFCFC, 0x8C8C8C, 0xE40058, 0xFCFCFC, 0x2C6CF8, false, false},
    {0x0000C8, 0x000000, 0xFFFFFF, 0xB8B8B8, 0x00D7D7, 0x000000, 0xFFFFFF, false, true},
}};
inline const Theme& theme(int index) { return themes[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(themes.size()) - 1))]; }

inline Rect frame(float width, float height) { return {48, 36, width - 48, height - 92}; }
inline float headerBottom(float width, float height) { return frame(width, height).top + 76; }
inline float footerTop(float width, float height) { return frame(width, height).bottom - 64; }
inline float split(float width, float height) {
    const auto f = frame(width, height);
    return f.left + (f.right - f.left) * 0.57f;
}
inline Rect list(float width, float height) {
    const auto f = frame(width, height);
    return {f.left + 36, headerBottom(width, height) + 26, split(width, height) - 28, footerTop(width, height) - 18};
}
inline Rect panel(float width, float height) {
    const auto f = frame(width, height);
    return {split(width, height) + 32, headerBottom(width, height) + 26, f.right - 36, footerTop(width, height) - 18};
}
// The poster: 2:3, as tall as most of the panel, the facts under it.
inline Rect poster(float width, float height) {
    const auto p = panel(width, height);
    const float h = std::min((p.bottom - p.top) * 0.66f, (p.right - p.left) * 1.5f);
    const float w = h / 1.5f;
    return {p.left, p.top, p.left + w, p.top + h};
}
inline size_t visibleRows(float width, float height) {
    const auto l = list(width, height);
    return static_cast<size_t>(std::max(1.0f, (l.bottom - l.top) / row_height));
}
// `first`: the list's first shown row (whole rows: the list jumps a row at a time, like the old screens).
inline Rect row(size_t index, size_t first, float width, float height) {
    const auto l = list(width, height);
    const float top = l.top + (static_cast<float>(index) - static_cast<float>(first)) * row_height;
    return {l.left, top, l.right, top + row_height};
}
inline int hitRow(float x, float y, size_t count, size_t first, float width, float height) {
    const auto l = list(width, height);
    if (x < l.left || x > l.right || y < l.top || y > l.bottom) return -1;
    const size_t index = first + static_cast<size_t>((y - l.top) / row_height);
    return index < count && index < first + visibleRows(width, height) ? static_cast<int>(index) : -1;
}
// The first row to show so that `selected` stays two rows away from the list's edges.
inline size_t firstRow(size_t selected, size_t first, size_t count, float width, float height) {
    const size_t shown = visibleRows(width, height);
    if (count <= shown) return 0;
    const size_t margin = shown > 6 ? 2 : 0;
    if (selected < first + margin) first = selected > margin ? selected - margin : 0;
    else if (selected + margin + 1 > first + shown) first = selected + margin + 1 - shown;
    return std::min(first, count - shown);
}
// The arrows either side of the category's name in the header.
inline Rect categoryPrev(float width, float height) {
    const auto f = frame(width, height);
    const float cx = (f.left + f.right) * 0.5f, cy = (f.top + headerBottom(width, height)) * 0.5f;
    return {cx - 420, cy - 24, cx - 372, cy + 24};
}
inline Rect categoryNext(float width, float height) {
    const auto f = frame(width, height);
    const float cx = (f.left + f.right) * 0.5f, cy = (f.top + headerBottom(width, height)) * 0.5f;
    return {cx + 372, cy - 24, cx + 420, cy + 24};
}
}
