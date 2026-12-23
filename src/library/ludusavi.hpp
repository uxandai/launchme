#pragma once
// Save backups through Ludusavi (github.com/mtkennerly/ludusavi, MIT): its command line finds a game in
// its data set of save locations (from PCGamingWiki) and backs up or restores its saves, into the
// backup folder of Ludusavi's own configuration. Launchme finds Ludusavi (its own copy in
// <data>/tools/ludusavi, PATH, Flatpak) or downloads the newest release for this system. Portable.
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ludusavi {
std::filesystem::path ownFolder(const std::filesystem::path& data); // <data>/tools/ludusavi
// The program to run: Launchme's copy, else one on PATH, else Flatpak's wrapper; empty: none.
std::filesystem::path find(const std::filesystem::path& data);

// The latest release's asset for this system ("-win64.zip", "-linux.tar.gz", "-mac.tar.gz"), from GitHub's JSON.
struct Release {
    std::string tag;
    std::wstring url;
    std::string asset;
};
std::optional<Release> parseLatest(std::string_view json);
// Downloads and unpacks it into ownFolder (tar); an error text, empty on success. Worker threads only.
std::wstring install(const std::filesystem::path& data);

// How Launchme names a game to Ludusavi: its Steam app ID, its GOG ID, else its title.
struct Query {
    uint32_t steam_id = 0;
    std::string gog_id;
    std::wstring title;
};
std::vector<std::wstring> findArguments(const Query& query); // find --api ...
std::optional<std::wstring> parseFind(std::string_view json); // The best title; nullopt: not in the data set.
// Zapisy → Nazwa w Ludusavi: every title like `text` (find --api --multiple --fuzzy), best first.
std::vector<std::wstring> searchArguments(const std::wstring& text);
std::vector<std::wstring> parseFindAll(std::string_view json, size_t limit = 15);

// backup / restore of one game: --api --force [--wine-prefix <prefix>] [--full-limit <keep>] [--backup <id>] <title>.
// keep: full backups Ludusavi keeps of it (0: its own setting); backup: the one to restore (empty: the newest).
// folder: a backup goes to another folder than Ludusavi's own (--path; Launchme's copy made before a restore,
// one full backup and no differential ones there); a restore reads from it. Without one Ludusavi restores from
// its restore.path, which need not be the backup.path it backs up to: always name backupFolder() to it.
std::vector<std::wstring> operationArguments(bool restore, const std::wstring& title, const std::filesystem::path& wine_prefix,
                                             int keep = 0, const std::wstring& backup = {}, const std::filesystem::path& folder = {});
// What a backup would copy: backup --preview --api --force [--wine-prefix <prefix>] <title>.
std::vector<std::wstring> previewArguments(const std::wstring& title, const std::filesystem::path& wine_prefix);
struct Outcome {
    bool ok = false;
    uint32_t games = 0;  // Games processed.
    uint64_t bytes = 0;
    uint32_t files = 0;
    std::wstring title;  // Of the (first) game.
    std::vector<std::wstring> paths; // Its files, the first few.
};
Outcome parseOperation(std::string_view json);

// The backups Ludusavi keeps: `backups --api [title]` (every game's without a title).
struct Backup {
    std::wstring name;    // Its ID for restore --backup.
    std::wstring when;    // ISO 8601, as Ludusavi writes it.
    uint64_t seconds = 0; // The same as Unix seconds (0: unreadable).
    std::wstring comment;
    bool locked = false;
};
struct GameBackups {
    std::filesystem::path folder; // The game's folder of backups.
    std::vector<Backup> backups;  // Newest first.
};
// folder: as with a restore above, or Ludusavi lists its restore.path.
std::vector<std::wstring> backupsArguments(const std::wstring& title = {}, const std::filesystem::path& folder = {});
std::map<std::wstring, GameBackups> parseBackups(std::string_view json);
uint64_t parseWhen(std::string_view iso); // "2026-12-18T14:32:05.123Z" / "+01:00" -> Unix seconds.
// Its config.yaml: a portable copy's, Flatpak's, else the user's (%APPDATA%\ludusavi, ~/.config/ludusavi).
std::filesystem::path configFile(const std::filesystem::path& program);
// Its backup folder (config.yaml's backup.path); empty when it does not say.
std::filesystem::path backupFolder(const std::filesystem::path& program);

// Ludusavi's own games (config.yaml's customGames), which win over its data set. Pure; `config` is the file's text.
std::vector<std::wstring> customTitles(std::string_view config);
// The text with a game of that name whose files are `files` (folders, files; empty: the game taken out): a new
// entry, or the one there with its files replaced and the rest of it kept. Nullopt: a layout not understood.
std::optional<std::string> withCustomGame(std::string_view config, const std::wstring& title, const std::vector<std::filesystem::path>& files);
}
