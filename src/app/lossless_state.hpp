#pragma once
// Lossless Scaling (src/app/lossless.cpp): the player's copy of it, once found.
#include "../platform/lossless_scaling.hpp"

#include <filesystem>

namespace launcher_state {
struct Lossless {
#ifdef LAUNCHME_UI_TEST
    lossless_scaling::Backend backend; // The tests' own: the real program is never looked for, started or sent a key.
#else
    lossless_scaling::Backend backend = lossless_scaling::system();
#endif
    std::filesystem::path program; // Empty: not installed, or not looked for yet.
    bool looking = false;
    bool busy = false;             // Waiting for the game to press its shortcut.
};
} // namespace launcher_state
