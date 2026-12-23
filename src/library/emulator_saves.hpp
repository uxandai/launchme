#pragma once
// Where emulators keep their saves, with or without EmuDeck: each emulator's own data folder (a
// portable one beside its program, else the per-user one in AppData or Documents; on Linux XDG and
// Flatpak), and the paths its own configuration names (retroarch.cfg, RPCS3's vfs.yml, Vita3K's
// config.yml, melonDS.toml, PCSX2.ini, DuckStation's settings.ini, Cemu's settings.xml, yuzu-family
// qt-config.ini, xemu.toml, scummvm.ini). Folders linked elsewhere (EmuDeck's saves) are followed.
//   emulatorFolders  every save folder of an emulator: its whole backup;
//   locate           one game's saves, found by its ROM's ID (src/library/game_serials.hpp) or name:
//     RetroArch, melonDS   <rom stem>.* in the save and state folders;
//     Dolphin, PrimeHack   Wii\title\00010000\<id>, GC GCI files and StateSaves of its disc ID;
//     PCSX2, DuckStation   save states by serial, DuckStation's per-game memory cards by title or serial
//                          (PCSX2's memory cards are shared: `shared`);
//     RPCS3, PPSSPP, Vita3K, shadPS4   save folders of its serial;
//     Eden, Citron, yuzu   nand\user\save\0…0\<user>\<title ID>, account\<user>\<title ID> (forks found by their program's name or folder:
//                          Lichii, Suyu, Sudachi, Torzu…; the ID also by the game's name, from the emulator's list); Ryujinx through its save index (imkvdb.arc);
//     Switch 2 (set up by hand) and a Switch program of another name: as the yuzu family, or as Ryujinx, whichever its data looks like;
//     Azahar, Cemu         the title's save folder; ScummVM: <target>.* of its .scummvm file;
//     xemu, Xenia          shared (an HDD image, profiles): only the emulator's whole backup.
// Pure file reading: run on a worker.
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace emulator_saves {
struct Environment {
    std::filesystem::path app_data;       // %APPDATA% (Linux: ~/.config).
    std::filesystem::path local_app_data; // %LOCALAPPDATA% (Linux: ~/.local/share).
    std::filesystem::path home;
    std::filesystem::path documents;      // Documents (Windows), the home elsewhere.
    bool windows = true;
    // Data folders the player chose by emulator ID (Zapisy → the emulator → Folder danych): used instead of the one
    // found, for a fork or a folder of its own Launchme does not find.
    std::map<std::wstring, std::filesystem::path> folders;
};
Environment systemEnvironment(); // Also reads the chosen folders.

// The chosen data folder of an emulator (empty: found by itself), and choosing one (empty: automatic again).
bool knows(std::wstring_view emulator); // An emulator whose saves Launchme finds.
std::filesystem::path chosenFolder(std::wstring_view emulator);
bool chooseFolder(std::wstring_view emulator, const std::filesystem::path& folder);

// The emulator's save folders (and files: xemu's disk) that exist, each once.
std::vector<std::filesystem::path> emulatorFolders(std::wstring_view emulator, const std::filesystem::path& program, const Environment& environment);
// Its user data folder (shown with Otwórz folder); empty when none is found.
std::filesystem::path dataFolder(std::wstring_view emulator, const std::filesystem::path& program, const Environment& environment);

struct GameQuery {
    std::wstring emulator;          // emulators::catalog() ID.
    std::filesystem::path program;  // The emulator's program (not EmuDeck's launcher).
    std::filesystem::path rom;
    std::wstring title;             // The game's shown name.
};
struct GameSaves {
    std::vector<std::filesystem::path> items; // This game's save files and folders.
    std::wstring id;                          // The ID they were found by (serial, title ID).
    bool shared = false;                      // Saves (also) in a container of every game: the emulator's backup has them.
    bool known = true;                        // The emulator is one whose saves Launchme knows.
};
GameSaves locate(const GameQuery& query, const Environment& environment);
} // namespace emulator_saves
