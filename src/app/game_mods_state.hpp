#pragma once
// Opcje uruchamiania → Mody (src/app/game_mods.cpp, game_mods_panel.cpp): what each game's folder holds
// (scanned on a worker, kept for the session) and the one install or removal that may run at a time.
#include "../library/game_mods.hpp"
#include "../library/recommended_mods.hpp"
#include "../library/emulator_mods.hpp"
#include "../library/game_mods_install.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>

struct GameModsState {
    // A game's folder as last scanned, by gameKey: where its mods go and what is there.
    struct Scanned {
        game_mods::Target target;
        game_mods::State state;
        emulator_saves::GameQuery query;
        emulator_mods::Profile profile;
        std::vector<const game_mods::Recommendation*> recommendations;
        bool direct = false;
        bool emulator = false;
        std::wstring emulator_name; // An emulated game: its emulator's name ("PCSX2").
    };
    std::map<std::string, Scanned> scanned;
    std::set<std::string> scanning;
    uint64_t scan_generation = 0; // Bumped when every scan is stale (an install, a new folder).

    // The panel's game and its choices per mod (game_mods::all_mods order).
    std::string key;
    std::wstring confirmed_warning;
    std::array<std::string, game_mods::mod_count> methods;
    // Rows by ModRow::id: they move as groups open and mods come and go.
    std::string confirm_row; // The one awaiting confirmation of an overlap or anti-cheat warning.
    bool anticheat_confirmed = false;
    std::string remove_row;  // The one whose "Usuń" was pressed once: the next press removes.
    bool emulator = false;  // The panel's target is an emulator: ReShade alone, its folder fixed.
    bool rows_scanned = false; // The rows shown came from a scan: they stay while the folder is read again.
    bool adopted = false;   // The installed mods' methods were taken over from the first scan.
    // The newest versions, looked up once: empty while unknown.
    std::array<std::wstring, game_mods::mod_count> newest;
    bool newest_asked = false;
    bool busy = false;
    uint64_t job_generation = 0;
    std::string job_key;    // The game the running job is for (its panel may have closed).
    Game job_game;
    std::filesystem::path job_root; // Its installation.
    std::string job_overrides;      // The WINEDLLOVERRIDES its mods needed before the job (Steam on Linux).
    std::shared_ptr<std::atomic_bool> cancel;
};
