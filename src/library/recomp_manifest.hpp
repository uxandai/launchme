#pragma once
// Recompy: a port's recomplauncher.json (format 1, documented at
// https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md): the files of the player's
// own copy it needs, the step that prepares the game from them, how it starts and its settings files.
// Paths a manifest names stay inside the game's folder; whatever leaves it is ignored.
#include "recomp_catalog.hpp"

#include <map>

namespace recomp {
struct Check {
    std::vector<std::string> ids;
    std::string file, iso9660, xdvdfs, n64_id;
    std::string nx; // nxnative's inputs: the game's title ID, or "keys" (nxnative.hpp).
};
struct Input {
    enum class Role { game, disc, dlc, update, key, other };
    std::string id;
    std::wstring label, help;
    Role role = Role::game;
    bool optional = false, file = true, folder = false;
    std::vector<std::string> extensions; // Lower case, without the dot; empty: any file.
    Check check;
    std::string sha256;
    std::string into, name;  // Copied into this folder of the game (under this name).
    bool unpack = false;     // An Xbox disc image: its files go into `into`.
    bool sheet = false;      // The game reads the .cue / .gdi / .m3u itself, not the data track.
    std::vector<std::string> games; // The pack's games it belongs to.
};
struct Option { std::string id; std::wstring label, note; std::vector<std::string> arguments; bool on = false; };
struct Command {
    std::vector<std::string> programs, arguments;
    std::vector<std::pair<std::string, std::string>> environment;
    std::vector<std::string> done; // Files the step leaves.
    std::wstring label;
    explicit operator bool() const { return !programs.empty(); }
};
struct Place { std::string path, condition; };
struct Config {
    std::string format; // "ini", "toml", "json".
    std::vector<Place> files;
    std::string game_path;
    std::vector<std::pair<std::string, std::string>> ensure, always, fresh; // Missing keys, every time, a new file's.
};
struct Achievement {
    uint32_t id = 0;
    std::wstring title, description;
    std::string event, trigger, type, icon;
    uint32_t points = 5;
    uint32_t native_id = 0;
    bool bonus = false;
};
struct AchievementList {
    std::string game, source, console, versions, rich_presence;
    std::vector<std::string> voids;
    std::vector<Achievement> achievements;
};
struct PackGame { std::string id; std::wstring name; std::vector<std::string> arguments, inputs; std::vector<Achievement> achievements; };
struct Manifest {
    std::vector<Input> inputs;
    Command start, prepare;
    std::vector<Option> options;
    std::vector<Config> config;
    std::vector<std::string> saves;
    std::vector<PackGame> games; // More than one game in one release.
    std::vector<Achievement> achievements; // Optional Recomp Achievements list (SPEC v1).
    const Input* input(std::string_view id) const;
};
std::optional<Manifest> parseManifest(std::string_view text, System system);
// Standalone Recomp Achievements SPEC v1 list JSON (<config>/recomps/lists/<id>.json).
std::optional<AchievementList> parseAchievementList(std::string_view text);

// What the variables of a manifest stand for.
struct Context {
    std::filesystem::path install;
    std::map<std::string, std::filesystem::path> inputs; // As the game should get them (gamePath).
    std::filesystem::path home, documents, local, roaming;
    std::filesystem::path data() const { return install / L"recompdata"; }
};
void fillUserFolders(Context& context);
// "{data}/x" → text; nullopt when it names a file the player did not give (the argument is left out).
std::optional<std::wstring> expand(std::string_view text, const Context& context);
std::vector<std::wstring> expandArguments(const std::vector<std::string>& arguments, const Context& context);
// A path below the game's folder; empty for one that would leave it.
std::filesystem::path insidePath(std::string_view text, const Context& context);
std::filesystem::path configFile(const Config& config, const Context& context); // Empty: outside, or none.
// The program of a step for `system` that is there; of a Mac application its own program. An .AppImage entry finds the one in the folder whatever its name.
std::filesystem::path programOf(const Command& command, const Context& context, System system);
// One program argument line, quoted where needed.
std::wstring commandLine(const std::vector<std::wstring>& arguments);

// Settings files. Keys are "Section/key" (ini, toml) or a path of names (json).
struct Edit { std::string key, value; bool path = false; bool only_missing = false; };
std::string editConfig(std::string text, const std::string& format, const std::vector<Edit>& edits);
bool writeConfigs(const Manifest& manifest, const Context& context);

// The player's file for an input.
enum class Verdict { good, unchecked, missing, wrong_kind, wrong_game, damaged };
struct Checked { Verdict verdict = Verdict::missing; std::string found; bool usable() const { return verdict == Verdict::good || verdict == Verdict::unchecked; } };
// Worker: reads headers (and hashes a file whose exact SHA-256 is known).
Checked checkInput(const Input& input, const std::filesystem::path& path, const std::function<bool()>& cancel = {});
std::filesystem::path gamePath(const Input& input, const std::filesystem::path& picked);
// Which of `inputs` a dropped file suits best: a check that names it, then its extension; -1: none.
int inputFor(const Manifest& manifest, const std::filesystem::path& path, const std::map<std::string, std::filesystem::path>& given);
// Everything required is there (a pack: everything one of its games needs).
bool complete(const Manifest& manifest, const std::map<std::string, std::filesystem::path>& given);
std::vector<const PackGame*> playable(const Manifest& manifest, const std::map<std::string, std::filesystem::path>& given);
}
