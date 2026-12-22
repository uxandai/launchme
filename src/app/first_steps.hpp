#pragma once
// The setup both first runs share: Tryb TV's walkthrough ends with it (tour.cpp) and the desktop window
// keeps it as the "Jak zacząć" card (getting_started.cpp). One progress for both, so a step taken in one
// is done in the other. The list differs a little per system.
#include "../i18n/i18n.hpp"

#include <cstdint>
#include <span>

namespace first_steps {
// The bit in AppSettings::start_done: never renumbered.
enum class Id : int { accounts = 0, keys = 1, roms = 2, own_game = 3, tv_mode = 4, windows_games = 5 };
struct Step {
    Id id;
    const wchar_t* title;
    const wchar_t* line; // What it gives, short enough for a list or a tile.
    const wchar_t* hint; // What to do there, shown when it opens; nullptr: the place says it.
    wchar_t icon;        // desktop_ui::glyph.
};
// In the order offered. `desktop`: with the step to Tryb TV, which Tryb TV itself leaves out.
std::span<const Step> steps(bool desktop);
}
