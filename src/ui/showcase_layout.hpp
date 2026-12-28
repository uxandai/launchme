#pragma once
// Gablota (AppSettings::HomeLayout::showcase), a home of one game at a time: its box in 3D with what it came on on the
// left (big_box_view.hpp), its name huge on the right, the previous and next names over and under it, paler and more blurred
// the further they are. Up and Down change the game, LB/RB the category; Left and Right walk Graj and "…". Laid across
// (AppSettings::showcase_across) the names and their dates stand along a line at the foot: Left and Right change the game.
#include "big_box_view.hpp"
#include "settings_view.hpp"

#include <algorithm>
#include <cmath>

namespace showcase_layout {
constexpr float reach = 2.6f; // Names drawn on either side.
struct Layout {
    float width = 0, height = 0;
    bool across = false;
    float unit() const { return height / 1080; }
    float titleLeft() const { return std::max(width * 0.526f, 930 * unit()); }
    float titleWidth() const { return std::max(200.0f, width - titleLeft() - 60 * unit()); }
    float middle() const { return height * (across ? 0.400f : 0.4815f); }  // Of the name.
    float floor() const { return height * (across ? 0.716f : 0.8417f); }   // Where the box stands.
    float boxCentre() const { return titleLeft() * 0.381f; }
    float share() const { return across ? 0.76f : 1.0f; } // Of the box and what lies beside it, against the upright layout's.
    float mediumRight() const { return boxCentre() + (titleLeft() - 80 * unit() - boxCentre()) * share(); } // As near the smaller box.
    // The front of the box, as if it faced the viewer; `shown`: its scan's proportions (0: the kind's).
    settings_ui::Rect box(const game_case::Kind& kind, float shown = 0) const {
        const float u = unit(), aspect = shown > 0 ? shown : game_case::aspect(kind);
        const float usual = kind.package == game_case::Package::big_box ? 735 * u : 720 * u * (0.45f + 0.55f * game_case::height(kind));
        const float h = std::min(usual, 640 * u / std::max(0.2f, aspect)) * share(), w = h * aspect;
        return {boxCentre() - w * 0.5f, floor() - h, boxCentre() + w * 0.5f, floor()};
    }
    // The square a console turns in.
    settings_ui::Rect console() const {
        const float side = std::min((across ? 720 : 850) * unit(), titleLeft() - 70 * unit()), cx = titleLeft() * 0.485f, cy = middle() + (across ? 10 : 24) * unit();
        return {cx - side * 0.5f, cy - side * 0.5f, cx + side * 0.5f, cy + side * 0.5f};
    }
    settings_ui::Rect focused(const game_case::Kind& kind, bool turning) const { return turning ? console() : box(kind); }
    // Across: the band the box stands in, the line and the words over it; one name's room and the middle of the one `offset` away.
    float bandTop() const { return 150 * unit(); }
    float bandFoot() const { return height * 0.772f; }
    float line() const { return height * 0.888f; }
    float pitch() const { return std::clamp(width * 0.20f, 260 * unit(), 420 * unit()); }
    float stop(float offset) const { return width * 0.5f + offset * pitch(); }
    // A name's place in the list of cards: only for its size and entrance, the words are laid out as they are drawn.
    float slot(float offset) const { return middle() + offset * 150 * unit(); }
};
}
