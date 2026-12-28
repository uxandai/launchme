#pragma once
// Aurelia is an optional out-of-process Steam integration. Only its documented CLI is used;
// credentials and session files belong to Aurelia, in Launchme's isolated profile.
#include "../net/json.hpp"
#include "../model/game.hpp"
#include "../friends/steam_friends.hpp"
#include "../library/steam_achievements.hpp"
#include "../model/game_details.hpp"
#include "../library/collections.hpp"
#include <functional>
#include <iterator>
#include <string_view>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace aurelia {
inline constexpr wchar_t latest_url[] = L"https://api.github.com/repos/Drackrath/Aurelia/releases/latest";
// The compat list: the Aurelia releases this Launchme was checked with, oldest first. The first is the
// oldest it works with: an older one is reported (a notification at start, the Aurelia panel, Ustawienia)
// and games do not start through it until it is updated. The last is the one Launchme installs and
// updates to. A newer Launchme moves the list on (adds releases, raises the first).
inline constexpr const wchar_t* compatible_versions[] = {
    L"v0.3.1", L"v0.4.0", L"v0.4.1",
    L"v0.5.0", L"v0.5.1", L"v0.5.2", L"v0.5.3", L"v0.5.4", L"v0.5.5", L"v0.5.6", L"v0.5.7", L"v0.5.8",
    L"v0.6.0", L"v0.6.1", L"v0.6.2",
    L"v0.7.0", L"v0.7.1"
};
inline constexpr std::wstring_view minimum_version = compatible_versions[0];
inline constexpr std::wstring_view pinned_version = compatible_versions[std::size(compatible_versions) - 1];
// missing: none installed (or its version unreadable); outdated: older than the minimum, refused;
// older: supported, the pinned one is newer (an update is offered); supported: from the list's range;
// newer: past the list, not checked with this Launchme (it is used, and said so).
enum class Support { missing, outdated, older, supported, newer };
Support support(std::wstring_view installed);
// The installed release is `version` or later: for options an older one would refuse.
bool atLeast(std::wstring_view installed, std::wstring_view version);
inline constexpr std::wstring_view stand_in_version = L"0.7.0", device_name_version = L"0.7.1";
// GitHub's API address of one release (a tag from the list).
std::wstring releaseUrl(std::wstring_view version);
// The release asset for this system and the name it is installed under (<root>/<release>/<name>).
#ifdef _WIN32
inline constexpr wchar_t asset_name[] = L"aurelia_windows_x86_64.exe";
inline constexpr wchar_t executable_name[] = L"aurelia_windows_x86_64.exe";
#elif defined(__APPLE__)
#ifdef __aarch64__
inline constexpr wchar_t asset_name[] = L"aurelia_macos_arm64";
#else
inline constexpr wchar_t asset_name[] = L"aurelia_macos_x86_64";
#endif
inline constexpr wchar_t executable_name[] = L"aurelia";
#elif defined(__aarch64__)
inline constexpr wchar_t asset_name[] = L"aurelia_linux_arm64";
inline constexpr wchar_t executable_name[] = L"aurelia";
#else
inline constexpr wchar_t asset_name[] = L"aurelia_linux_x86_64";
inline constexpr wchar_t executable_name[] = L"aurelia";
#endif
using Cancel = std::function<bool()>;
using Event = std::function<void(const json::Value&)>;
// Lines a running command reads on its stdin while it runs: a sign-in's Steam Guard code, or
// "cancel". Written by the UI, sent by the transport's loop.
struct Input {
    std::mutex mutex;
    std::vector<std::string> lines;
    void write(std::string line) { std::lock_guard lock(mutex); lines.push_back(std::move(line)); }
    std::vector<std::string> take() { std::lock_guard lock(mutex); return std::exchange(lines, {}); }
};
enum class Command {
    // login: Aurelia's own console (password, Steam Guard). login_qr and login_password are the
    // in-app sign-ins of `--json login` (events on stderr, stdin kept open for the code and cancel).
    login_qr, login_password,
    health, login, logout, reconnect, library, libraries, info, achievements, friends, presence,
    chat_history, chat_send, chat_live, join, install, downloads, cancel_install, update, verify, uninstall,
    play, launch_targets, running, stop, available, cloud_list, cloud_sync, dlc, enable_dlc, disable_dlc,
    manifests, pin, unpin, downgrade, branches, set_branch, move,
    // Aurelia's install backlog: pause keeps the partial files, stop (cancel_install) leaves the entry
    // "aborted", resume continues it (a long command, like install), forget drops the entry.
    install_pause, install_resume, install_forget,
    // Library maintenance: relink points Steam at files already moved (no copy), import registers files
    // already on disk in a library, duplicates reports games installed in several libraries (read only).
    relink, import_files, duplicates,
    workshop_browse, workshop_status, workshop_install, workshop_subscribe, workshop_unsubscribe,
    // Steam's collections, read only: pull fetches the cloud's into Aurelia's store (never push or sync,
    // which change the account), list names them, show (text: its id) gives one's games.
    collections_pull, collections_list, collections_show,
    // `config game <id>`, read only: the game's own settings (cloud_sync_effective: whether `play` syncs its saves).
    game_config,
    // aureliaworks, the stand-in for the Steam client (`text`: "on", "auto": only while Steam is not running,
    // "off"); turned on it is downloaded too. A game's licence is always asked of Steam first.
    stand_in,
    // macOS, the Windows Steam client in Aurelia's own Wine prefix, which its Windows games run through: the Wine
    // it uses (folder: the program), and what is there (read only), its installation, sign-in and removal.
    steam_wine_runner, steam_wine_status, steam_wine_install, steam_wine_login, steam_wine_uninstall,
    standalone // Host-side workflow; never passed directly to the CLI.
};
struct Request {
    Command command = Command::health;
    uint32_t app = 0, depot = 0;
    uint64_t id = 0; // SteamID, manifest ID or Workshop ID; never a floating-point conversion.
    // Free text of the command (chat message, branch, presence, cloud resolution). Linux, install
    // and play: the build, "linux" (native) or "windows" (through Aurelia's Proton/Wine); empty:
    // install a native build when the game has one, play what launchStandalone selected.
    // macOS: "macos" (native) or "windows" (through the Windows Steam client in Wine).
    std::wstring text;
    std::filesystem::path folder;
    bool steam = true;
    std::wstring language = L"english";
    enum class Direction { both, down, up } direction = Direction::both;
    bool auto_cloud = false;
    bool delete_files = false; // install_forget: also remove the entry's safe partial files.
    bool force = false; // stop: end the recorded process tree at once (taskkill /F), as Zamknij grę does.
    // login_password: the password, given to the child as AURELIA_PASSWORD (never on a command line).
    std::wstring secret;
    std::wstring device; // login_qr, login_password: the name Steam shows for this sign-in (device_name_version).
    uint64_t lobby = 0; // join, and standalone started to join a friend (`id`): the lobby they are in.
    std::shared_ptr<Input> input; // login_qr, login_password: lines for the child's stdin.
    // play, cloud_sync, standalone: the game's Aurelia log (Opcje uruchamiania → Log Aurelii). They run
    // with -vv and all they write is appended there (play in this child, AURELIA_NO_DAEMON; a sync
    // through the daemon, which relays its output); standalone notes each step.
    std::filesystem::path log;
    std::wstring workshop_cursor;
};
struct Reply {
    bool ok = false, cancelled = false;
    json::Value data;
    std::wstring error;
};
struct InstallationInfo { std::filesystem::path executable; std::wstring version; };
struct Release { std::wstring version, url; uint64_t size = 0; std::string sha256; };
struct Runtime {
    std::filesystem::path executable, profile;
    uint32_t query_timeout_ms = 90000;
    // "NAME=value" lines added for its programs (macOS: what the Wine its games run with needs).
    std::function<std::vector<std::string>()> environment = {};
};
// macOS: the Windows Steam client in Wine, as `steam-wine status` tells it.
struct SteamWine { bool known = false, runner = false, installed = false, signed_in = false; };
SteamWine steamWine(const Reply& reply);
std::wstring daemonEndpoint(const std::filesystem::path& profile);
// The daemon's identity marker for an endpoint (upstream's version_marker_path): next to its socket on
// Linux, in the temp folder named after the pipe on Windows.
std::filesystem::path daemonMarker(const std::wstring& endpoint);
// A Steam account's name as `login -u` takes it: not an option, no spaces or control characters.
bool validAccount(std::wstring_view name);
using Transport = std::function<Reply(const Request&, const Cancel&, const Event&)>;
std::vector<std::wstring> arguments(const Request& request);
Reply invoke(const Runtime& runtime, const Request& request, const Cancel& cancelled, const Event& event = {});
Transport transport(Runtime runtime);
Reply checked(const Request& request, Reply reply);
Reply launchStandalone(const Transport& invoke, Request request, const Cancel& cancel, const Event& event = {});
bool saveLibraryCache(const std::filesystem::path& folder, uint64_t account, const json::Value& games);
std::optional<json::Value> loadLibraryCache(const std::filesystem::path& folder, uint64_t account);
InstallationInfo installed(const std::filesystem::path& root);
std::optional<Release> parseRelease(std::string_view body);
bool allowedDownload(std::wstring_view url);
Reply installRelease(const std::filesystem::path& root, const Release& release, const Cancel& cancel,
                     const std::function<void(uint64_t, uint64_t)>& progress = {});
// Versioned executables are published with an atomic pointer; an update never replaces an in-use EXE.
bool publish(const std::filesystem::path& root, const Release& release, const std::filesystem::path& downloaded);

std::optional<uint64_t> integer(const json::Value* value);
std::string text(const json::Value& value, std::string_view key);
bool flag(const json::Value& value, std::string_view key);
std::optional<std::vector<Game>> library(const json::Value& value, uint64_t account);
// `collections list`: Steam's collections as Aurelia keeps them, without their games; the dynamic ones
// (filter-based: Steam computes them) are left out. Ids as Launchme's ("user-collections.<id>").
std::optional<std::vector<SteamCollection>> collectionList(const json::Value& value);
// `collections show <id>`: that collection's games.
std::optional<std::vector<uint32_t>> collectionMembers(const json::Value& value);
// `running`: the games Aurelia runs now (launched through `play`); nothing when the answer is not that list.
std::optional<std::vector<uint32_t>> runningApps(const json::Value& value);
// Aurelia is the library (account, owned and installed games, collections, play time) instead of the
// Steam client: it is on and either replaces Steam for every game ("Aurelia jako zamiennik Steam") or
// there is no Steam client signed in here (no steam.exe or no account in loginusers.vdf).
inline bool librarySource(bool active, bool replaces_steam, bool steam_signed_in) { return active && (replaces_steam || !steam_signed_in); }
FriendsResult friends(const json::Value& value);
SteamAchievements achievements(const json::Value& value);
GameDetails details(const json::Value& value);
struct Download {
    uint32_t app = 0; std::wstring name, status; Installation progress;
    // A backlog entry (paused, stopped or interrupted) that no process is downloading.
    bool backlog = false;
    uint64_t speed = 0;
    std::optional<uint64_t> eta;
};
std::optional<std::vector<Download>> downloads(const json::Value& value);
// `duplicates --json`: a game installed in several libraries; `keep` is the live copy, the rest are stale.
struct Duplicate { uint32_t app = 0; std::wstring name; std::vector<std::filesystem::path> stale; uint64_t reclaimable = 0; };
std::optional<std::vector<Duplicate>> duplicates(const json::Value& value);
enum class CloudState { unknown, checking, files, empty, syncing, synced, conflicts, incomplete, failed };
struct Cloud {
    CloudState state = CloudState::unknown; size_t files = 0, conflicts = 0; uint64_t checked = 0; std::wstring error;
    std::vector<std::wstring> issues;
};
Cloud cloud(const Reply& reply, bool sync);
const wchar_t* cloudLabel(CloudState state);
const wchar_t* cloudShort(CloudState state); // The state alone (a row's value, the icon's tooltip).
struct Dlc { uint32_t app = 0; std::wstring name; std::optional<bool> owned, installed, disabled; };
std::optional<std::vector<Dlc>> dlcs(const json::Value& value);
struct ChatMessage { uint64_t timestamp = 0; bool self = false; std::wstring text; };
std::optional<std::vector<ChatMessage>> chatHistory(const json::Value& value);
bool validGame(const Game& game);
}
