#pragma once
// Rounded or square: every button, window, list, field and bar of the interface takes its shape from here
// (AppSettings::tv_square / desktop_square, set by Launcher::applyScheme). Tiles and covers have their own
// setting (Renderer::tileShape); objects - cases, discs, cards, controllers - keep the shape they have.
#include <d2d1helper.h>

namespace corners {
inline bool square = false;
inline D2D1_ROUNDED_RECT rect(const D2D1_RECT_F& r, float x, float y) { return D2D1::RoundedRect(r, square ? 0 : x, square ? 0 : y); }
// A round button, knob or tick.
inline D2D1_ROUNDED_RECT round(D2D1_POINT_2F centre, float radius) {
    return rect(D2D1::RectF(centre.x - radius, centre.y - radius, centre.x + radius, centre.y + radius), radius, radius);
}
}
