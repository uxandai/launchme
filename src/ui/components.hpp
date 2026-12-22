#pragma once
// The small parts every screen is put together from, in Tryb TV and in the desktop window: a screen fills in
// what it knows (where, how much, focused or not) and Renderer::draw gives the part its size, colours and
// shape for the window it is in, dark or light. A new screen takes these before drawing a shape of its own.
//
//     draw(ui::Bar{.left = x, .right = x + 200, .y = y, .value = 0.4f});
//     const float w = draw(ui::Chip{.text = L"Natywna", .left = x, .y = y, .tone = ui::Tone::good});
//
// Larger ones have functions of their own: drawButton / desktopButton, desktopField, glassPanel (dialogs),
// desktopCard, drawKeyCap. Implemented in components_renderer.cpp.
#include <d2d1.h>
#include <dwrite.h>

#include <optional>
#include <string>

#include "settings_view.hpp"

namespace ui {
using Rect = settings_ui::Rect;

// What a coloured part says: nothing special, the interface's accent, good, rare / gold, wrong; `plate`: dark,
// for words on a picture.
enum class Tone { neutral, accent, good, gold, danger, plate };

// A card: a list's row, a tile of facts. `lit`: with the focus or under the pointer (0..1).
struct Card { Rect r; float radius = 16; float lit = 0; float alpha = 1; };

// How far something is. `value` below 0: under way, nobody knows how far (a light goes back and forth).
struct Bar {
    float left = 0, right = 0, y = 0; // Its middle line.
    float value = 0;
    float height = 4;
    float alpha = 1;
    std::optional<D2D1_COLOR_F> ink = {}; // The accent when not given.
    bool faint = false;                   // Nothing to show yet: only a weak track.
};

// A slider's track with its knob; `steps`: marks on it.
struct Slider { float left = 0, right = 0, y = 0; float level = 0; bool focused = false; bool available = true; bool muted = false; int steps = 0; float alpha = 1; };

// An on / off switch by its right edge; `on` 0..1 (it slides).
struct Switch { float right = 0, y = 0; float on = 0; bool locked = false; float hover = 0; };

// The mark of a chosen or finished thing: a filled disc with a check.
struct Check { float x = 0, y = 0; float radius = 11; Tone tone = Tone::accent; float alpha = 1; };

// A few words in a pill. `width` 0: as wide as its words (draw returns it).
struct Chip {
    std::wstring_view text = {};
    float left = 0, y = 0;
    Tone tone = Tone::neutral;
    bool outline = false; // Only a line around it.
    bool solid = false;   // Filled with its colour: a count, a new thing.
    float alpha = 1;
    float hover = 0;
    float height = 0;        // The window's 20, Tryb TV's 26.
    float max_width = 10000; // Words past it end with "…".
    IDWriteTextFormat* font = nullptr;
};

// How far a list has scrolled, in the list's own units (points or rows): nothing when all of it fits.
struct Scrollbar { float x = 0, top = 0, bottom = 0; float offset = 0, range = 0, page = 0; float alpha = 1; bool hover = false; };

} // namespace ui
