#pragma once
#include "settings_view.hpp"

#include <algorithm>
#include <cstddef>

// The Strips home (AppSettings::HomeLayout::strips): every tile of the category is a strip from the top of the
// screen to its foot, slanted or straight; the focused one is wide. A card's rectangle is its strip at half height.
namespace strips_layout {
constexpr int before = 2; // Narrow strips kept in view before the focused one.
constexpr float foot = 104; // The words stand above it: the button hints are below.
struct Layout {
    float width, height;
    bool slanted = true;
    float tilt() const { return slanted ? height * 0.118f : 0.0f; } // From the foot of an edge to its top.
    float narrow() const { return std::clamp(height * 0.2f, 130.0f, 300.0f); }
    // The wide strip; a short row widens it so that the strips always reach the right side.
    float wide(size_t count) const {
        const float usual = std::min(height * 0.76f, width * 0.6f);
        return std::max(usual, width + tilt() - (count > 0 ? static_cast<float>(count - 1) : 0.0f) * narrow());
    }
    float focusLeft(size_t selected, size_t count) const {
        const float first = -tilt() * 0.5f, kept = first + static_cast<float>(std::min<size_t>(selected, before)) * narrow();
        // Near the end of the row the strips stay against the right side: more of the earlier ones show.
        const float last = width + tilt() * 0.5f - wide(count) - static_cast<float>(count > selected ? count - selected - 1 : 0) * narrow();
        return std::min(std::max(kept, last), first + static_cast<float>(selected) * narrow());
    }
    float left(size_t index, size_t selected, size_t count) const {
        const float focus = focusLeft(selected, count);
        if (index <= selected) return focus - static_cast<float>(selected - index) * narrow();
        return focus + wide(count) + static_cast<float>(index - selected - 1) * narrow();
    }
    float stripWidth(size_t index, size_t selected, size_t count) const { return index == selected ? wide(count) : narrow(); }
    float lean(float y) const { return tilt() * (0.5f - y / std::max(1.0f, height)); } // The edge's shift at a height.
};
}
