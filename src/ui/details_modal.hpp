#pragma once
// The details page as a card in the middle of the screen: where it stands and the canvas its page is laid out on.
#include "settings_view.hpp"

#include <algorithm>

namespace details_modal {
struct Layout {
    float width = 1600, height = 900;
    // On a small screen (a handheld) the card takes nearly all of it.
    static constexpr float above = 36, below = 78; // below: the button hints.
    float cardWidth() const { return std::min({width - 2 * 48, (height - above - below) * 1.66f, 1360.0f}); }
    float cardHeight() const { return std::min(height - above - below, cardWidth() / 1.6f); }
    float scale() const { return std::clamp(cardWidth() / 1420.0f, 0.72f, 1.0f); }
    float canvasWidth() const { return cardWidth() / scale(); }
    float canvasHeight() const { return cardHeight() / scale(); }
    settings_ui::Rect card() const {
        const float w = cardWidth(), h = cardHeight(), x = (width - w) * 0.5f, y = above + (height - above - below - h) * 0.5f;
        return {x, y, x + w, y + h};
    }
    // A point of the screen on the page's canvas.
    float canvasX(float x) const { return (x - card().left) / scale(); }
    float canvasY(float y) const { return (y - card().top) / scale(); }
};
}
