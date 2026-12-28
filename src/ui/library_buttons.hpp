#pragma once
#include "settings_view.hpp"

// The buttons beside a library view's list (Szczegółowy, Scena, Album, Big Box): Graj / Instaluj, Szczegóły and "…".
// Both ways to pick a game are there, so what A does on its row (Domyślna akcja gry) is never a third thing.
namespace library_buttons {
inline constexpr int play = 0, details = 1, menu = 2, count = 3;
// `room`: the row's whole width; the primary one gives way first.
inline settings_ui::Rect rect(int index, float left, float top, float room, float primary_width, float details_width, float menu_width, float height, float gap) {
    const float primary = std::min(primary_width, room - details_width - menu_width - 2 * gap);
    if (index <= play) return {left, top, left + primary, top + height};
    const float x = left + primary + gap;
    if (index == details) return {x, top, x + details_width, top + height};
    return {x + details_width + gap, top, x + details_width + gap + menu_width, top + height};
}
}
