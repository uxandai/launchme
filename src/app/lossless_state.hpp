#pragma once
// Lossless Scaling (src/app/lossless.cpp): the player's copy of it, once found.
#include "../platform/lossless_host.hpp"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>

namespace launcher_state {
struct Lossless {
#ifdef LAUNCHME_UI_TEST
    lossless_scaling::Backend backend; // The tests' own: the real program is never looked for, started or sent a key.
    lossless_scaling::Session session;
#else
    lossless_scaling::Backend backend = [] { auto real = lossless_scaling::system(); real.version = lossless_scaling::libraryVersion; return real; }();
    lossless_scaling::Session session{lossless_scaling::engine()};
#endif
    std::filesystem::path program; // Empty: not installed, or not looked for yet.
    std::string version;           // Its library's.
    bool window_open = false;      // The program itself runs: its library takes one at a time.
    bool looking = false;
    bool missing = false;          // Looked for and not there.
    double frames = 0;             // What was last seen with its own frames, and when: the panel shows it while it is set aside.
    uint64_t frames_at = 0;
    bool busy = false;             // Waiting for the game to press its shortcut.
    // Its library over a game, without its window (lossless_engine.hpp): the game, and what was last shown of it.
    std::string scaled;
    int shown = 0;
    uint64_t note_at = 0; // When what is measured over it goes to the log, once each time it comes on.
    uint64_t next_look = 0;
    // The profile of the edited game, or of the one under the panel, in its settings, as chosen so far.
    std::string key;
    lossless_scaling::ProfileGame game;
    std::string settings; // The file it came from.
    std::optional<lossless_scaling::Profile> profile; // nullopt: nothing to choose from (never run, or another version's file).
    bool more = false;                                // "Zaawansowane" is open in the panel.
    uint64_t save_at = 0;                             // Written a moment after the last change; 0: nothing to write.
    std::shared_ptr<std::mutex> turn = std::make_shared<std::mutex>(); // Its file and its start: one worker at a time.
};
} // namespace launcher_state
