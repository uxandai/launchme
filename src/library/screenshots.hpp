#pragma once
// Screenshot gallery model, scanner and storage: Steam's userdata screenshots (including
// screenshots.vdf and thumbnails/), Launchme's own screenshot folder (with a JSON index and
// subfolder fallback), sorting (newest first), grouping by game, saving and safe deletion.
#include "../model/game.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace screenshots {

enum class Source { launchme, steam, folder }; // folder: one the player added (ScanOptions::extra).

struct Entry {
    std::string id;
    Source source = Source::launchme;
    std::filesystem::path path;
    std::filesystem::path thumbnail; // Steam thumbnails/<file> when present; empty otherwise.
    std::string game_key;            // Matched library key (gameKey(game)); empty if unmatched.
    uint32_t app_id = 0;             // Steam app_id (0 when non-Steam or unknown).
    std::wstring game_name;
    uint64_t captured_at = 0;        // Unix seconds.
    uint32_t width = 0, height = 0;
    uint64_t file_size = 0;
    bool video = false;              // A clip.
    uint32_t seconds = 0;            // Its length, once its picture was read (0: not known yet).
};

bool isVideo(const std::filesystem::path& file); // By its extension: mp4, mkv, webm, mov.

// Lightweight game descriptor copied onto worker threads for matching screenshots to library games.
struct GameInfo {
    std::string key;
    uint32_t app_id = 0;
    uint64_t shortcut_id = 0;
    std::wstring name;
    GameSource source = GameSource::steam;
    std::filesystem::path folder; // Where it is installed; empty when it is not.
};

struct GameGroup {
    std::string key;       // game_key when matched, else normalized game_name fallback.
    std::wstring name;
    uint64_t latest_at = 0;
    std::vector<size_t> indices; // Indices into the scanned Entry vector (newest first).
};

struct SteamVdfRecord {
    uint64_t creation = 0;
    std::string filename;
    std::string thumbnail;
    std::wstring caption;
};

struct SteamVdfData {
    // Key: "<app_id_str>/<lower_filename>"
    std::unordered_map<std::string, SteamVdfRecord> records;
    // Key: "<app_id_str>" (used for non-Steam shortcuts in Steam screenshots.vdf)
    std::unordered_map<std::string, std::wstring> shortcut_names;
};

struct ScanOptions {
    std::filesystem::path own_folder;
    std::filesystem::path steam_root;
    uint64_t steam_account = 0; // SteamID64; 0 scans all userdata folders found under steam_root.
    bool include_steam = true;
    std::vector<std::filesystem::path> extra; // More folders to show; Launchme never writes to them.
    std::vector<GameInfo> games;
};
inline constexpr size_t max_extra_folders = 32;

// Default save folder when AppSettings::screenshots_folder is empty:
// Pictures/Launchme on Windows and Linux, falling back to <config>/screenshots.
std::filesystem::path defaultFolder();

// Effective save folder: custom folder if non-empty, else defaultFolder().
std::filesystem::path effectiveFolder(const std::filesystem::path& configured);

// Pure text-VDF parser for <steam_root>/userdata/<account32>/760/screenshots.vdf.
SteamVdfData parseSteamScreenshotsVdf(std::string_view vdf);

// Scans Steam's userdata screenshots for one account (or all accounts when steam_account == 0).
std::vector<Entry> scanSteam(const std::filesystem::path& steam_root, uint64_t steam_account,
                             const std::vector<GameInfo>& games);

// Scans Launchme's own screenshot folder (index + subfolder fallback).
std::vector<Entry> scanOwnFolder(const std::filesystem::path& folder, const std::vector<GameInfo>& games);

// Scans a folder the player added, with its subfolders. A picture belongs to the game its subfolder is named after,
// else to the one installed around the folder, else to the one its own file name begins with ("Hades 2026-12-23.png"),
// else to the one the folder is named after; with none of them it is shown under the folder's name.
std::vector<Entry> scanExtraFolder(const std::filesystem::path& folder, const std::vector<GameInfo>& games);

// What an added folder is called: its name, or its parent's when it is only "screenshots" (.minecraft/screenshots: Minecraft).
std::wstring folderTitle(const std::filesystem::path& folder);

// The folder of pictures inside one picked whole (a game's or an instance's own folder with "screenshots" in it), or the
// picked one itself.
std::filesystem::path pictureFolder(const std::filesystem::path& picked);

// Minecraft's own screenshots on this computer, where its launcher keeps them (they need not exist); empty when unknown.
std::filesystem::path minecraftFolder();

// Scans all enabled sources, deduplicates by normalized path, and sorts newest-first.
std::vector<Entry> scanAll(const ScanOptions& options);

// Groups a newest-first Entry list by game. When alphabetical is false, games are ordered by
// most recent screenshot first; when true, by game name (case-insensitive).
std::vector<GameGroup> groupByGame(const std::vector<Entry>& entries, bool alphabetical = false);

// Sanitizes a game title into a cross-platform folder name.
std::wstring safeFolderName(std::wstring_view game_name);

// Writes encoded screenshot bytes into <folder>/<safeFolderName>/<YYYY-MM-DD_HH-MM-SS>.<ext>
// and updates <folder>/.launchme-screenshots.json. Returns the created Entry on success.
std::optional<Entry> saveCapturedBytes(const std::filesystem::path& folder, const GameInfo& game,
                                       std::span<const uint8_t> encoded, std::wstring_view extension,
                                       uint32_t width, uint32_t height, uint64_t now);

// A clip recorded elsewhere (platform/clip_recorder.hpp): moved beside the game's screenshots, named and indexed as they are.
std::optional<Entry> adoptClip(const std::filesystem::path& folder, const GameInfo& game, const std::filesystem::path& recorded, uint64_t now);

// Deletes a screenshot (and its Steam thumbnail when present) and cleans the Launchme index.
// When move_to_trash is true, tries the OS trash first and falls back to filesystem removal.
bool removeEntry(const Entry& entry, const std::filesystem::path& own_folder, bool move_to_trash = true);

// Formats a unix timestamp in local time as "YYYY-MM-DD HH:MM" (empty if 0).
std::wstring formatTimestamp(uint64_t unix_seconds);

// Formats just the date portion in local time as "YYYY-MM-DD" (empty if 0).
std::wstring formatDate(uint64_t unix_seconds);

} // namespace screenshots
