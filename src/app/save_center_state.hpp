#pragma once
// Zapisy (src/app/save_center*.cpp): what the Settings category knows of every game's backups, read
// on a worker: Ludusavi's backups (`backups --api`) and Launchme's own of emulated games and whole
// emulators (src/library/save_snapshots.hpp), one game's save files and the emulators' folders.
#include "../library/emulator_saves.hpp"
#include "../library/ludusavi.hpp"
#include "../library/save_snapshots.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace launcher_state {

struct SaveEmulator {
    std::wstring id, name;
    std::filesystem::path program, data;
    bool chosen = false; // `data` is the folder the player chose (emulator_saves::chooseFolder).
    std::vector<std::filesystem::path> folders;
    uint32_t files = 0;
    uint64_t bytes = 0;
};

struct SaveCenterState {
    // Ludusavi: its backups by its title, its backup folder.
    std::map<std::wstring, ludusavi::GameBackups> ludusavi;
    std::filesystem::path ludusavi_folder;
    std::map<std::wstring, ludusavi::GameBackups> ludusavi_undo; // Ludusavi's copies made before a restore.
    uint64_t own_bytes = 0, ludusavi_bytes = 0;                  // Launchme's backups, Ludusavi's folder.
    // Launchme's own: game key -> the game's backups; emulator ID -> the emulator's.
    std::map<std::string, std::vector<save_snapshots::Snapshot>> games, emulators;
    std::map<std::string, std::wstring> titles; // Game key -> the name its backups were made under.
    std::vector<SaveEmulator> found;            // The emulators found on this PC, with their save folders.
    bool loaded = false, loading = false, again = false;
    bool emulators_known = false; // The last reading had the emulators found (the ROM scan had run).
    uint64_t generation = 0;
    int filter = 0; // The list: 0 every game, 1 with a backup, 2 without protection.
    int sort = 0;   // 0 last played, 1 last backup, 2 name.
    std::wstring query; // Szukaj gry: only the games whose name has it.
    bool all = false;   // Every game, not only the first ones (Pokaż wszystkie).
    // One game's page: its saves where the emulator keeps them (looked up when the page opens).
    std::string located_key;
    emulator_saves::GameSaves located;
    bool locating = false, located_done = false;
    std::set<std::string> busy; // Game keys and "emu:<id>" with a backup or restore running.
    // Nazwa w Ludusavi (one game's page): what was typed, Ludusavi's titles like it.
    std::string title_for;      // The game key the search is for.
    std::wstring title_query;
    std::vector<std::wstring> title_found;
    bool title_searching = false, title_searched = false;
    // A game's first backup: what Ludusavi took it for and what it would copy, for the player to confirm.
    struct Check {
        std::string key;
        std::wstring title;        // Empty when done: a game Ludusavi does not know.
        ludusavi::Outcome preview;
        bool running = false, done = false;
    } check;
};

} // namespace launcher_state
