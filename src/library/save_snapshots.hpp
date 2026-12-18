#pragma once
// Launchme's own save backups (emulators' saves, which Ludusavi's data set does not know): a bucket
// folder per game or emulator (<data>\save-backups\games\<key>, …\emulators\<id>) holding one folder
// per backup, named by its time (20261218-143205), with snapshot.tsv and data\<n>\ for its n-th item
// (a save file or a whole folder). A backup whose files are the same as the newest one's (names,
// sizes, times) is not made again; the oldest go past `keep`. A restore first copies what is there
// now into <bucket>\_undo (one, replaced each time), so it can be undone. Pure file work: workers only.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace save_snapshots {
struct Snapshot {
    std::wstring name;       // The folder's name (its ID for restore).
    uint64_t when = 0;       // Unix seconds.
    uint64_t bytes = 0;
    uint32_t files = 0;
    bool undo = false;       // The copy made before the last restore.
    std::vector<std::filesystem::path> items; // What it holds, where it came from.
};
struct Result {
    bool ok = false;
    bool unchanged = false;  // Nothing new since the newest backup: none made.
    uint32_t files = 0;
    uint64_t bytes = 0;
    std::wstring name, error;
};
using Cancelled = std::function<bool()>;

// Copies `items` (files or folders; missing ones are skipped) as a new backup; `title` and `key`
// describe the bucket (about.txt) for the list of every backup.
Result create(const std::filesystem::path& bucket, const std::vector<std::filesystem::path>& items, int keep,
              const std::wstring& title, const std::string& key, const Cancelled& cancelled = {});
// Newest first; the undo copy last.
std::vector<Snapshot> list(const std::filesystem::path& bucket);
// Puts a backup's items back where they were (a folder's contents replaced whole).
Result restore(const std::filesystem::path& bucket, const std::wstring& name);

struct Bucket {
    std::filesystem::path folder;
    std::wstring title;
    std::string key;
};
std::vector<Bucket> buckets(const std::filesystem::path& root); // Its subfolders with about.txt.
std::filesystem::path bucketFor(const std::filesystem::path& root, const std::string& key);
// Every backup under these roots past `limit` bytes in all goes, oldest first; each bucket's newest one and
// the copies made before a restore stay. Returns the backups removed and the bytes freed.
struct Pruned { uint32_t removed = 0; uint64_t freed = 0; uint64_t total = 0; /* What is left. */ };
Pruned limit(const std::vector<std::filesystem::path>& roots, uint64_t limit);
// Bytes of every backup under these roots (as their snapshot.tsv count them).
uint64_t total(const std::vector<std::filesystem::path>& roots);
// Files and bytes under paths (a file or folder each), each counted once.
std::pair<uint32_t, uint64_t> measure(const std::vector<std::filesystem::path>& items);
} // namespace save_snapshots
