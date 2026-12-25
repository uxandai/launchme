#pragma once
// Gablota (AppSettings::HomeLayout::showcase), a home of one game at a time: its box in 3D with what it came on on the
// left (big_box_view.hpp), its name huge on the right, the previous and next names over and under it, paler and more blurred
// the further they are. Up and Down change the game, LB/RB the category; Left and Right walk Graj and "…".
#include "big_box_view.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>

namespace showcase_layout {
constexpr float reach = 2.6f; // Names drawn on either side.
struct Layout {
    float width = 0, height = 0;
    float unit() const { return height / 1080; }
    float titleLeft() const { return std::max(width * 0.526f, 930 * unit()); }
    float titleWidth() const { return std::max(200.0f, width - titleLeft() - 60 * unit()); }
    float middle() const { return height * 0.4815f; }  // Of the name.
    float floor() const { return height * 0.8417f; }   // Where the box stands.
    float boxCentre() const { return titleLeft() * 0.381f; }
    float mediumRight() const { return titleLeft() - 80 * unit(); }
    // The front of the box, as if it faced the viewer; `shown`: its scan's proportions (0: the kind's).
    settings_ui::Rect box(const game_case::Kind& kind, float shown = 0) const {
        const float u = unit(), aspect = shown > 0 ? shown : game_case::aspect(kind);
        const float usual = kind.package == game_case::Package::big_box ? 735 * u : 720 * u * (0.45f + 0.55f * game_case::height(kind));
        const float h = std::min(usual, 640 * u / std::max(0.2f, aspect)), w = h * aspect;
        return {boxCentre() - w * 0.5f, floor() - h, boxCentre() + w * 0.5f, floor()};
    }
    // A name's place in the list of cards: only for its size and entrance, the words are laid out as they are drawn.
    float slot(float offset) const { return middle() + offset * 150 * unit(); }
};
}
