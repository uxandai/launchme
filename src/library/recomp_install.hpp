#pragma once
// Recompy: installing, updating and removing a port. A release is downloaded from its project's own
// page, checked against the catalogue's SHA-256, unpacked beside the game's folder and only then moved
// in: an update replaces the release's files alone (what the game made stays) and any failure puts the
// old ones back. Then the player's files go in, the settings are written and the port's own setup step
// runs. Worker threads only; outside effects go through Services.
#include "recomp_manifest.hpp"
#include "../net/http.hpp"
#include "../platform/helper_process.hpp"

#include <optional>
#include <set>
#include <tuple>

namespace recomp {
struct Installed {
    std::string id;           // App::id.
    std::wstring name;        // Shown and used in the library.
    std::string version, tag;
    std::string origin, title_id, achievements_folder; // From the catalogue at install time.
    System system = System::windows;
    std::filesystem::path folder, program;
    std::wstring arguments;
    std::vector<std::pair<std::wstring, std::wstring>> environment;
    std::map<std::string, std::filesystem::path> inputs;
    std::set<std::string> options;
    std::vector<std::string> files;                 // The release's own, relative, UTF-8.
    std::map<std::string, std::string> library;     // Pack game (empty: the port itself) → id in "Moje gry".
    std::vector<std::tuple<std::string, std::wstring, std::wstring>> games; // A pack's: id, name, arguments.
    std::string manifest;                           // As installed; empty: none.
    int64_t installed_at = 0;
    bool ready = false;                             // Can be played (nothing left to set up).
    bool foreign = false;                           // An application found on this Mac, made by another program: never deleted.
};
struct State {
    std::filesystem::path root; // Where new games go; empty: the default.
    std::filesystem::path switch_folder; // Where the player keeps their Switch games (nxnative.hpp); empty: not said.
    std::vector<Installed> games;
    Installed* find(const std::string& id);
    const Installed* find(const std::string& id) const;
};
State loadState(const std::filesystem::path& folder);
bool saveState(const State& state, const std::filesystem::path& folder);
bool updateAvailable(const Installed& game, const App& app);

enum class Phase { download, verify, unpack, files, prepare, finish };
struct Progress { Phase phase = Phase::download; uint64_t done = 0, total = 0; bool approximate = false; std::wstring text; };
enum class Error { none, cancelled, network, unavailable, checksum, blocked, archive, storage, space, input, prepare, wrong_system, program, needs };

struct Request;
struct Outcome;
struct Services {
    std::function<HttpResponse(const std::wstring& url)> fetch;
    // To `file`, resumed when part of it is there; `progress` with the bytes so far.
    std::function<bool(const std::wstring& url, const std::filesystem::path& file, const std::function<void(uint64_t)>& progress)> download;
    std::function<bool(const std::filesystem::path& archive, const std::filesystem::path& folder)> unpack; // Everything that is not a .zip.
    std::function<helper_process::Result(const std::filesystem::path& program, const std::filesystem::path& folder, const std::vector<std::wstring>& arguments,
                                         const helper_process::Environment& environment, const std::function<void(std::string_view)>& line)> run;
    std::function<void(const Progress&)> progress;
    std::function<bool()> cancelled;
    std::function<int64_t()> now;
    std::function<std::optional<uint64_t>(const std::filesystem::path& folder)> free_space; // Bytes; empty: the disk's own.
    std::function<Outcome(const Request&, const Services&)> engine; // Builds an App::engine game; empty: on this machine.
};
Services systemServices(std::function<bool()> cancelled, std::function<void(const Progress&)> progress);

struct Request {
    App app;
    System system = System::windows;
    std::filesystem::path root;    // The recomps' folder.
    std::filesystem::path config;  // <config>/recomps: downloads and save copies.
    std::map<std::string, std::filesystem::path> inputs;
    std::set<std::string> options;
    std::optional<Installed> previous;
    bool download = true;          // False: only the setup again, with other files.
};
struct Outcome {
    Error error = Error::none;
    std::wstring detail;          // The setup step's last words.
    std::string input;            // Error::input: which one is wrong.
    bool needs_inputs = false;    // Unpacked; the release asks for files that were not given.
    bool installer = false;       // The release is a setup program: the player runs it.
    Installed game;
    bool ok() const { return error == Error::none; }
};
Outcome install(const Request& request, const Services& services);
// Copies what the manifest lists as saves to <config>/saves/<id>/<time>; the newest ten stay.
bool backupSaves(const Installed& game, const std::filesystem::path& config, int64_t now);
// Removes the game's folder (its saves copied first). Only a folder this module made.
bool uninstall(const Installed& game, const std::filesystem::path& config, int64_t now);
std::filesystem::path gameFolder(const std::filesystem::path& root, const App& app);

// Tests: the files of `staging` into `folder` in place of `old`; all or nothing. `keep`: not replaced when there.
bool swapFiles(const std::filesystem::path& staging, const std::filesystem::path& folder, const std::filesystem::path& backup,
               const std::vector<std::string>& old, const std::set<std::string>& keep, std::vector<std::string>& files);
std::filesystem::path releaseRoot(const std::filesystem::path& unpacked); // The one top folder of an archive, else itself.
}
