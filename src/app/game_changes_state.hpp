#pragma once
// "Co ta gra ma inaczej" (src/app/game_changes.cpp): what a game can have of its own, and what the page remembers.
#include "../library/metadata_overrides.hpp"
#include "../model/launch_options.hpp"
#include "../store/game_music.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace launcher_state {
enum class GameChange { metadata, display, music, program, arguments, variables, tool, compat, emulator, account, aurelia, provider,
                        limit, gpu, hdr, lossless, dualsense, dll, before, started, exited, log, aurelia_log };
struct GameChanges {
    std::vector<GameChange> rows;               // By row of the page.
    std::map<GameChange, std::wstring> undone;  // Put back since the panel opened: what it was.
    metadata::Override metadata;                // As they were before their "Cofnij".
    std::optional<game_music::Track> track, undone_track; // Its track now; the one put back.
    LaunchOptions compat;
    bool busy = false, copying = false;
    // Copied from a game, for the others (this run).
    std::map<GameChange, std::wstring> copied;
    LaunchOptions copied_compat;
    std::wstring copied_from;
    std::string copied_key;
};
} // namespace launcher_state
