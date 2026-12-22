#pragma once

#include "../model/game.hpp"
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace storage {

// Persistent directory-size cache (storage-cache.tsv): avoids re-walking game folders
// whose manifest does not report SizeOnDisk / install_size unless their top-level
// directory mtime changed or the user explicitly refreshes.
struct CacheEntry {
    uint64_t mtime = 0;       // Top-level directory/file write timestamp (opaque steady count).
    uint64_t bytes = 0;
    uint64_t measured_at = 0; // Unix seconds.
};

struct Cache {
    std::unordered_map<std::string, CacheEntry> entries; // Key: normalized UTF-8 path (lowercased on Windows).
    bool loaded = false;
    bool dirty = false;
};

enum class CacheKind { artwork, trailers, mods, logs };

struct CacheBucket {
    CacheKind kind = CacheKind::artwork;
    uint64_t bytes = 0;
    size_t files = 0;
};

struct DriveInfo {
    std::wstring root;       // e.g. L"C:\\" or L"/"
    std::wstring label;      // Volume label if available.
    uint64_t capacity = 0;
    uint64_t free = 0;
    uint64_t games_bytes = 0;
    size_t game_count = 0;
};

struct GameSizeEntry {
    std::string key;
    std::wstring name;
    GameSource source = GameSource::steam;
    std::wstring platform;
    std::wstring drive;
    uint64_t bytes = 0;
    uint64_t last_played = 0;
    bool from_manifest = false;
};

// Normalizes a filesystem path into a stable cache key.
std::string pathKey(const std::filesystem::path& path);
// Returns the best on-disk path representing a game's installation (directory or ROM file).
std::filesystem::path gamePath(const Game& game);
// The game's own file (its program or ROM), else its folder.
std::filesystem::path gameFile(const Game& game);
// Whether `folder` holds this game only: not the user's own folders or one above them, a drive, a system folder, a
// folder of games by its name, or one that another game's file (`others`) is in.
bool ownFolder(const std::filesystem::path& folder, const std::filesystem::path& home, const std::vector<std::filesystem::path>& others);
// What removing a game's files moves to the bin: its folder, its Mac application, else its file alone; empty: nothing.
std::filesystem::path trashTarget(const Game& game, const std::filesystem::path& home, const std::vector<std::filesystem::path>& others);
// Top-level directory or file mtime stamp (0 if inaccessible).
uint64_t pathStamp(const std::filesystem::path& path);
// Drive root string (e.g. "C:\\" on Windows, mount root on Linux).
std::wstring driveRoot(const std::filesystem::path& path);
#ifndef _WIN32
// Off Windows a drive is where it is mounted: the longest mount point the path is under (nothing is asked of the disk).
struct Mount { std::filesystem::path point; std::string source; };
std::vector<Mount> mounts();
std::filesystem::path mountOf(const std::filesystem::path& path, const std::vector<Mount>& mounts);
#endif
// Volume label for a drive root (empty if unavailable).
std::wstring driveLabel(const std::wstring& root);

// Loads/saves storage-cache.tsv (UTF-8 TSV, atomic durable write).
Cache loadCache(const std::filesystem::path& file);
bool saveCache(const Cache& cache, const std::filesystem::path& file);

// Fast, zero-walk size lookup: uses manifest size_bytes first, then single ROM file_size,
// then cached directory size (without walking the filesystem).
uint64_t fastGameSize(const Game& game, const Cache& cache);

// Walks a folder (never following symlinks / reparse points) to compute total bytes.
// Stops immediately when cancel becomes true.
uint64_t measurePath(const std::filesystem::path& path, const std::atomic_bool& cancel, size_t max_entries = 250000);

// Resolves a game's size using: (1) manifest size_bytes, (2) valid mtime-matched cache entry
// (when !force), (3) background measurePath (updating cache).
uint64_t resolveGameSize(const Game& game, Cache& cache, bool force, const std::atomic_bool& cancel, bool* measured_disk = nullptr);

// Aggregates drive capacity/free space and installed game totals per drive.
std::vector<DriveInfo> buildDrives(const std::vector<GameSizeEntry>& games, const std::filesystem::path& config_dir);

// Measures Launchme's own clearable caches (keeps user-selected art & manual crops untouched).
std::vector<CacheBucket> measureCaches(const std::filesystem::path& config_dir, const std::filesystem::path& video_dir,
                                       const std::atomic_bool& cancel);

// Clears one clearable cache bucket safely (never touches artwork/selections or *.manual-focus).
bool clearCache(CacheKind kind, const std::filesystem::path& config_dir, const std::filesystem::path& video_dir);

// Moves a game file or installation directory safely to the OS Recycle Bin / FreeDesktop Trash / macOS' Trash.
// Refuses root drives or shallow system paths as a safety guard.
bool movePathToTrash(const std::filesystem::path& path);
#ifndef _WIN32
// FreeDesktop's Trash: <data>/Trash for what is on the same file system as `data` ($XDG_DATA_HOME), else
// <the other one's top folder>/.Trash-<user ID>, so that nothing is copied between drives.
bool moveToFreedesktopTrash(const std::filesystem::path& path, const std::filesystem::path& data);
#endif
#ifdef __APPLE__
bool moveToMacTrash(const std::filesystem::path& path); // src/mac/trash_mac.mm
#endif

// Formats bytes cleanly ("124.5 GB", "840 MB", "12 KB", "0 B").

} // namespace storage
