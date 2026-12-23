#pragma once
// nxnative (https://github.com/seedds/nxnative, MIT): turns the player's own copy of a Switch or Switch 2
// game into a Mac application that runs the game's code directly on Apple silicon. macOS only; here is
// what the Stores' "Switch" tab needs of it:
//   the list    which games it knows and how well they run (https://github.com/heyflorin/nx-game-list), read
//               into a recomp::Catalog, so the tab, a game's page and the installer are Recompy's own;
//   this Mac    what building asks for (Apple silicon, macOS, Xcode, tools) and what of it is there;
//   a build     fetches nxnative's own scripts, runs them on the player's files and takes the application;
//   found       applications built elsewhere (NX Play, by hand).
// No game, key or link to one comes from here: the player gives a dump of their own cartridge or purchase,
// and prod.keys of their own console, which is only passed on by its path.
// The interface to nxnative is its docs/frontends.md. Everything but the reads of the disk is portable.
#include "recomp_install.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nxnative {
inline constexpr const char* engine_name = "nxnative";
inline constexpr const char* repository = "seedds/nxnative";
inline constexpr const wchar_t* project_page = L"https://github.com/seedds/nxnative";
inline constexpr const wchar_t* list_page = L"https://heyflorin.github.io/nx-game-list/";
inline constexpr const wchar_t* xcode_page = L"https://apps.apple.com/app/xcode/id497799835";
inline constexpr const wchar_t* brew_page = L"https://brew.sh";
inline constexpr const wchar_t* system_page = L"https://support.apple.com/macos";

// ---- The list ----
std::optional<recomp::Catalog> parseList(std::string_view bytes);
recomp::Source listSource();
std::filesystem::path saves(std::string_view game_id); // Where a built game keeps its saves (App::id); empty: none yet.
std::string gameId(std::string_view title_id); // "nx-0100000000010000": App::id.
// How a game does, App::genre: "works", "partial", "listed" (known to nxnative, nobody confirmed it), "broken".

// Pictures and facts of the games, from titledb (https://github.com/blawar/titledb): only names, texts and
// addresses of the shop's pictures are read. The file is large, so what the list needs of it is kept
// (<folder>/nxnative-art.json) and asked for again after a month.
inline constexpr const wchar_t* art_url = L"https://raw.githubusercontent.com/blawar/titledb/master/US.en.json";
struct Art { std::string icon, banner, publisher, genres, intro, released; };
std::map<std::string, Art> reduceArt(std::string_view titledb, const recomp::Catalog& list); // By App::id.
void applyArt(recomp::Catalog& list, const std::map<std::string, Art>& art);
std::map<std::string, Art> keptArt(const std::filesystem::path& folder, int64_t now, bool& stale);
std::map<std::string, Art> fetchArt(const std::filesystem::path& folder, const recomp::Catalog& list, int64_t now, const recomp::Download& download = {}); // Worker.

// ---- The player's files ----
// The title IDs a file or folder names: in its name, or in the tickets and archives of an .nsp.
std::vector<std::string> titleIds(const std::filesystem::path& path);
std::vector<std::filesystem::path> gameFiles(const std::filesystem::path& folder); // Images and packages, a few levels deep.
bool dump(const std::filesystem::path& folder); // Unpacked Switch 2 files: base/exefs, or exefs with the program.
enum class Part { base, update, dlc };
Part partOf(std::string_view title_id);
bool sameGame(std::string_view a, std::string_view b); // An update's and a DLC's ID lead to their game's.
recomp::Checked check(const recomp::Input& input, const std::filesystem::path& path);
// The player's folder with games, sorted by game (App::id).
struct Owned { std::filesystem::path base, update, dlc; int64_t version = 0; int add_ons = 0; };
std::map<std::string, Owned> scan(const std::filesystem::path& folder, const std::function<bool()>& cancelled = {}); // Worker.
int64_t recommended(std::string_view update); // "1.4.1 (v393216)" → 393216; -1: not said.
int suits(const recomp::Input& input, const std::filesystem::path& path); // For recomp::inputFor.

using Run = std::function<helper_process::Result(const std::filesystem::path& program, const std::vector<std::wstring>& arguments, const helper_process::Environment& environment)>;

// ---- This Mac ----
struct Machine {
    bool known = false;                 // Looked at.
    bool apple_silicon = false;
    std::string system;                 // "26.6".
    std::filesystem::path xcode;        // The newest Xcode's Contents/Developer; empty: none.
    std::string xcode_version;
    bool metal = false;                 // Its Metal toolchain is there (else a build downloads it).
    std::filesystem::path brew, python; // Python 3.12 or newer for arm64.
    std::vector<std::string> packages;  // Homebrew's names of what is missing; a build installs them.
};
struct Need { enum class Kind { chip, system, xcode, brew } kind; bool met = false; std::string found; };
std::vector<Need> needs(const Machine& machine);
bool able(const Machine& machine);
bool atLeast(std::string_view version, int major, int minor);
Machine inspect(const Run& run = {}); // Worker.

// ---- A build ----
// One line of `--progress json`: what it says, and the error its last "[RED]" message gave.
struct Follow {
    int stage = 0, stages = 0;
    std::string name, step, note, error, icon, version;
    double share = -1, eta = -1; // Of this step; -1: not known.
    bool line(std::string_view text); // False: nothing to show.
    recomp::Progress progress() const;
};
struct Plan { std::vector<std::wstring> arguments; helper_process::Environment environment; };
Plan plan(const recomp::Request& request, const Machine& machine, const std::filesystem::path& scripts, const std::filesystem::path& python,
          const std::filesystem::path& source, const std::filesystem::path& work, const std::filesystem::path& app);
recomp::Outcome build(const recomp::Request& request, const recomp::Services& services, const Machine& machine);
recomp::Outcome build(const recomp::Request& request, const recomp::Services& services); // On this Mac, looked at first.

// ---- A built game's settings (nxnative's launcher.json, schema 1) ----
struct Setting {
    enum class Kind { choice, range, toggle } kind = Kind::choice;
    std::string env, fallback, value;   // `fallback`: the tested default. `value`: what is chosen now.
    std::string section, needs;
    std::wstring label, note;
    std::vector<std::pair<std::string, std::wstring>> options;
    double low = 0, high = 0, step = 0;
    bool basic = false;
    bool on() const { return !options.empty() && value == options.front().first; } // toggle: options are on, off.
    bool valid(std::string_view text) const;
    void move(int direction);           // The next value; a choice goes round, a range stops at its ends.
    std::wstring shown() const;
};
std::vector<Setting> parseSettings(std::string_view text);
bool visible(const std::vector<Setting>& all, const Setting& one); // Its parent has the value it needs.
void applyChoices(std::vector<Setting>& all, std::string_view exported); // `defaults export <bundle ID> -`.
std::vector<Setting> loadSettings(const std::filesystem::path& app, const Run& run = {});                             // Worker.
bool saveSettings(const std::filesystem::path& app, const std::vector<Setting>& all, const Run& run = {}); // Worker: only what differs from the default is kept.

// ---- What is there already ----
struct Found { std::string title_id; std::wstring name; std::filesystem::path app; };
std::vector<Found> findApps(const std::vector<std::filesystem::path>& folders); // Worker.
std::vector<std::filesystem::path> usualFolders();
recomp::Installed installedOf(const Found& found);
}
