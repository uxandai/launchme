// Which keys the in-game overlay takes from a game that keeps the focus (src/platform/overlay_keys.hpp). No hook is set.
#include "../src/platform/overlay_keys.hpp"

#include <iostream>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::cerr << "overlay keys: line " << __LINE__ << ": " #__VA_ARGS__ "\n"; return 1; } } while (false)

using namespace overlay_keyboard;

int main() {
    constexpr uint16_t tab = 0x09, enter = 0x0D, shift = 0x10, left_shift = 0xA0, escape = 0x1B, volume = 0xAF, print = 0x2C;
    Filter filter({true, false, tab});
    filter.held('W');
    CHECK(filter.idle());
    CHECK(filter.take({enter, true}, true) && !filter.idle() && filter.take({enter, true}, true) && filter.take({enter, false}, true) && filter.idle());
    // Held since before: the game's until it is let go.
    CHECK(!filter.take({'W', true}, true) && !filter.take({'W', false}, true) && filter.take({'W', true}, true) && filter.take({'W', false}, true));
    // The system's keys and combinations, and the overlay's own shortcut.
    CHECK(!filter.take({shift, true}, true) && !filter.take({left_shift, true}, true) && !filter.take({volume, true}, true) && !filter.take({print, true}, true));
    CHECK(!filter.take({.code = tab, .down = true, .alt = true}, true) && !filter.take({.code = 'S', .down = true, .control = true, .alt = true}, true));
    CHECK(!filter.take({.code = 'D', .down = true, .windows = true}, true) && !filter.take({.code = tab, .down = true, .shift = true}, true));
    CHECK(filter.idle() && !filter.take({tab, false}, true));
    CHECK(filter.take({tab, true}, true) && filter.take({tab, false}, true)); // Tab alone is the overlay's.
    CHECK(filter.take({.code = 'A', .down = true, .shift = true}, true) && filter.take({'A', false}, true));
    CHECK(filter.take({.code = 'A', .down = true, .control = true, .alt_gr = true}, true) && filter.take({'A', false}, true)); // "ą".
    // The Esc that closed the overlay: not the game's, until it is pressed again.
    CHECK(filter.take({escape, true}, true) && filter.take({escape, true}, false) && !filter.idle());
    CHECK(!filter.take({enter, true}, false) && filter.take({escape, false}, false) && filter.idle() && !filter.take({escape, true}, false));
    CHECK(!filter.take({0x1FF, true}, true));
    return 0;
}
