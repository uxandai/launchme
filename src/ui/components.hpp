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

// A row or a tile inside a dialog or a side panel: fainter than a card, with a rim of light when `rim`.
struct Plate { Rect r; float radius = 8; float hover = 0; bool rim = false, available = true; };

// What opens over everything else: a list of values, a small menu. Always opaque.
struct Popover { Rect r; float radius = 10; };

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
struct Switch { float right = 0, y = 0; float on = 0; bool locked = false; float hover = 0; uint64_t key = 0; }; // key: its knob slides (Renderer::rowKey).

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
    std::optional<D2D1_COLOR_F> tint = {}; // A colour of its own (a source's, a character's) instead of the tone's.
    std::optional<D2D1_COLOR_F> dot = {};  // A small lamp before the words: a state, a rating.
    wchar_t icon = 0;                      // Or a picture there.
};

// One of several to choose from: a filter, a tab, a switch in a row of them. The chosen one is filled with the
// accent, the others are quiet; the focus is Tryb TV's white pill or the window's ring.
struct Pick {
    Rect r;
    std::wstring_view text = {};
    bool selected = false, focused = false, available = true;
    float hover = 0;
    wchar_t icon = 0;
    Tone tone = Tone::accent; // What fills the chosen one.
    float alpha = 1;
    IDWriteTextFormat* font = nullptr;
};

// A line of a menu, a list or the column of sections on the left: the shape under its words. `current`: the one
// whose page is open; `plate`: it has a faint card at rest too (a list of things). In Tryb TV the focus is the
// white pill, on a plate only a lighter one. draw returns the ink for what is written on it.
struct Entry {
    Rect r;
    bool current = false, focused = false, plate = false;
    float hover = 0;
    bool danger = false; // It asks whether to remove something.
    float alpha = 1;
};

// The box of a text or search field; what is typed in it goes on top (Renderer::desktopTextField, fieldText).
struct Field { Rect r; bool focused = false; float hover = 0; float alpha = 1; };

// A choice's field: its value and a chevron, the list opens under it. `on`: something other than usual is chosen.
// Without a value only its box is drawn (its caller writes in it). draw returns the ink of the value.
struct Select { Rect r; std::wstring_view value = {}; wchar_t icon = 0; float hover = 0; bool open = false, on = false, available = true; };

// One of the sections along the top of a page: the open one lies on a pill of glass.
struct Tab { Rect r; std::wstring_view text = {}; bool current = false; float hover = 0; bool pill = true; };

// A button that is only a picture: nothing around it until the pointer comes, unless `plate`.
struct IconButton { Rect r; wchar_t icon = 0; float size = 14; float hover = 0; bool plate = false, active = false, pressed = false; float turn = 0; std::optional<D2D1_COLOR_F> ink = {}; float alpha = 1; };

// The small tile with a picture that says what a row is about.
struct IconTile { Rect r; wchar_t icon = 0; float radius = 10; bool glance = false; }; // glance: its own star in place of the icon.

// How far a list has scrolled, in the list's own units (points or rows): nothing when all of it fits.
struct Scrollbar { float x = 0, top = 0, bottom = 0; float offset = 0, range = 0, page = 0; float alpha = 1; bool hover = false; };

} // namespace ui
