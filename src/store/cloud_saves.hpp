#pragma once
// The stores' own cloud saves without their clients: GOG's (gog_cloud_saves.cpp, Galaxy's cloud storage) and
// Epic's (Legendary's sync-saves, driven by epic_legendary.cpp). Both remember what the two sides looked like
// after the last sync (a small file per game), so a change on one side is told apart from a change on both:
// only the latter is a conflict, and only the player settles it. Rules that hold everywhere:
//  - an empty cloud never deletes saves on this computer, and an empty folder never deletes the cloud's;
//  - before anything here is replaced, it is copied (Safety::backup); without that copy nothing is touched.
// File and network work: workers only. The save locations' rules follow Heroic (GPL-3.0) and Legendary.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cloud_saves {
using Cancel = std::function<bool()>;
enum class Side { automatic, cloud, local }; // Which one wins a conflict: asked, or the player's answer.
enum class Outcome { synced, downloaded, uploaded, conflict, unsupported, unreachable, failed, cancelled };
struct Result {
    Outcome outcome = Outcome::failed;
    uint32_t files = 0;
    int64_t cloud_time = 0, local_time = 0; // Unix seconds of the newest save of each side (a conflict shows them).
    std::string revision; // Both versions the player was shown, including their account.
};

// Copies what is on this computer now; `backup` false: it could not. `undo` puts that copy back.
struct Safety {
    std::function<bool(const std::vector<std::filesystem::path>&)> backup;
    std::function<void()> undo;
};

// The folders the stores' save locations are written with.
struct Folders {
    std::filesystem::path install, home, documents, local, roaming, local_low, saved_games;
    std::filesystem::path support, library; // A Mac's own builds.
    bool windows = true; // A Windows game (here or in a Wine prefix); false: a Mac build.
};
Folders systemFolders(const std::filesystem::path& install);                                       // This system's own.
Folders prefixFolders(const std::filesystem::path& install, const std::filesystem::path& prefix); // In a Wine prefix (its pfx).

// "<?SAVED_GAMES?>/Game", "%LocalAppData%/Game" (GOG); "{AppData}/Game/{EpicID}" (Epic). Empty: a folder that is
// not known here, or one nobody may sync whole (the home folder, Documents, a disk).
std::filesystem::path gogLocation(std::string_view location, const Folders& folders);
std::filesystem::path epicLocation(std::string_view location, const Folders& folders, std::string_view account);
// `path` with each part spelled as it is on disk (Windows' names on a case-sensitive disk).
std::filesystem::path asOnDisk(const std::filesystem::path& path);
// A name from a cloud, safe to put under a save folder: no "..", no root, no drive.
bool safeRelative(std::string_view path);

struct LocalFile { std::string relative; std::filesystem::path path; uint64_t bytes = 0; int64_t time = 0; };
// Regular files under a folder (links left out); nullopt: unreadable, or more than saves ever are.
std::optional<std::vector<LocalFile>> localFiles(const std::filesystem::path& folder);
int64_t fileTime(const std::filesystem::path& file); // Unix seconds, 0 without it.
void setFileTime(const std::filesystem::path& file, int64_t seconds);
std::string lowered(std::string_view text); // ASCII only.

// ---- Epic: what Legendary said of a game's saves, asked without moving any ----
struct EpicProbe {
    enum class State { none, same, cloud_newer, local_newer, unsupported, unreachable, failed } state = State::failed;
    int64_t cloud = 0, local = 0; // 0: that side has none.
};
EpicProbe epicProbe(const std::vector<std::string>& lines);
enum class Step { nothing, download, upload, conflict };
struct EpicState { std::string account, fingerprint; int64_t cloud = 0; }; // After the last sync.
Step epicStep(const EpicProbe& probe, const std::optional<EpicState>& before, std::string_view fingerprint, Side side);
std::string fingerprint(const std::vector<LocalFile>& files); // Names, sizes and times.
std::optional<EpicState> readEpicState(const std::filesystem::path& file, std::string_view account);
bool writeEpicState(const std::filesystem::path& file, const EpicState& state);

struct EpicRequest {
    Folders folders;
    std::filesystem::path state; // The file of the last sync.
    Side side = Side::automatic;
    Safety safety;
    std::string expected_revision;
};
// Legendary, run with these arguments: its log lines, nullopt when it failed or was stopped.
using Legendary = std::function<std::optional<std::vector<std::string>>(const std::vector<std::wstring>&)>;
Result syncEpic(const std::string& app, const std::string& account, std::string_view location, const EpicRequest& request, const Legendary& run,
                const Cancel& cancel);
}
