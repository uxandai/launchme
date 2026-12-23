#pragma once
// The Kafle home (AppSettings::HomeLayout::hub): a row of the category's games, the focused one unfolded into its
// picture, and under it the places' tiles, always there. The Blades home shows the same between its blades.
#include "places.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace hub_layout {
using places::Rect;
struct Layout {
    float width = 1600, height = 900;
    float left = 57, right = 57;     // Kept free at the sides (Blades: its blades).
    float top = 104;
    static constexpr float gap = 16, foot = 88; // foot: the button hints.
    float rowHeight() const { return std::clamp((height - top - foot) * 0.46f, 190.0f, 420.0f); }
    float poster() const { return rowHeight() * 2.0f / 3.0f; }
    float wide() const { return std::min(rowHeight() * 16.0f / 9.0f, (width - left - right) * 0.62f); }
    // The focused card stands at the left; the one before it stays in view, cut by the edge.
    void target(size_t index, size_t selected, float& x, float& y, float& size, float& aspect) const {
        const float step = poster() + gap, focus = left;
        size = rowHeight();
        y = top;
        aspect = (index == selected ? wide() : poster()) / size;
        x = index <= selected ? focus - static_cast<float>(selected - index) * step : focus + wide() + gap + static_cast<float>(index - selected - 1) * step;
    }
    places::Grid grid(int columns) const { return {{left, top + rowHeight() + 40, width - right, height - foot}, columns, 2}; }
};
}

// The blades: upright tabs with a bulging edge, the pages before the open one at the left, those after it at the right.
namespace blade_layout {
constexpr float strip = 62, bulge = 24, outer = 0;
struct Layout {
    float width = 1600, height = 900;
    int count = 5, current = 2;
    float leftSide() const { return outer + strip * static_cast<float>(current); }
    float rightSide() const { return width - outer - strip * static_cast<float>(count - 1 - current); }
    // How far a blade's edge leans towards the page at a height: out in the middle, back at both ends.
    float edge(float y) const {
        const auto smooth = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); };
        const float at = y / std::max(1.0f, height);
        return bulge * (smooth((at - 0.13f) / 0.13f) - smooth((at - 0.72f) / 0.13f));
    }
    // The strip of blade `index` at its middle height (the open page has none).
    places::Rect tab(int index) const {
        if (index < current) { const float x = outer + strip * static_cast<float>(index); return {x, 0, x + strip + bulge, height}; }
        if (index > current) { const float x = width - outer - strip * static_cast<float>(count - index); return {x - bulge, 0, x + strip, height}; }
        return {};
    }
    int hit(float x, float y) const {
        if (y < 0 || y > height) return -1;
        for (int i = 0; i < current; ++i) if (x < outer + strip * static_cast<float>(i + 1) + edge(y)) return i;
        for (int i = count - 1; i > current; --i) if (x > width - outer - strip * static_cast<float>(count - i) - edge(y)) return i;
        return -1;
    }
    hub_layout::Layout page() const { return {width, height, leftSide() + bulge + 44, width - rightSide() + bulge + 44, 132}; }
};
}
