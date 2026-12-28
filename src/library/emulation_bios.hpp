#pragma once
// Emulation BIOS verifier: builds an incremental MD5 index of the user's BIOS folder(s) cached
// by (path, size, mtime) so unchanged files are never re-hashed, and reports per-system BIOS
// readiness before launching emulated games. Never downloads BIOS files: the player's own are recognised by
// checksum wherever they are ("Znajdź moje BIOS-y", also inside .zip archives) and copied where emulators look.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace emulation_bios {

struct Requirement {
    std::string system_folder; // Matches emulation_platforms folder ("psx", "ps2", "saturn", "dreamcast"...)
    std::wstring display_name; // Primary expected filename ("scph5501.bin", ...)
    std::vector<std::string> accepted_names; // Lowercase alternative filenames (any one satisfies the rule)
    std::vector<std::string> known_md5s;     // Optional lowercase MD5s (matches even if renamed)
    bool optional = false;
};

struct IndexedFile {
    std::filesystem::path path;
    uint64_t size = 0;
    uint64_t mtime = 0;
    std::string md5;
};

struct Index {
    std::vector<std::filesystem::path> roots;
    std::vector<IndexedFile> files;
};

struct SystemStatus {
    bool needs_bios = false;
    bool ready = true;
    std::vector<std::wstring> found;
    std::vector<std::wstring> missing_required;
    std::vector<std::wstring> missing_optional;
};

const std::vector<Requirement>& requirements();

// A file by its checksum (emulation_bios_known.cpp).
struct Known { std::string_view system, name; uint32_t size; std::string_view md5; };
std::span<const Known> known();
const Known* identify(std::string_view md5);

// The player's files found on the disk: only files of a known size are read, so whole folders are quick.
struct Owned {
    const Known* known = nullptr;
    std::filesystem::path file; // The file itself, or the .zip it is in.
    std::string entry;          // Its name in the .zip; empty: the file.
};
struct Search { std::vector<Owned> files; std::vector<std::filesystem::path> firmware; bool stopped = false; size_t seen = 0; }; // firmware: PS3 and Vita .PUP files.
Search search(const std::vector<std::filesystem::path>& roots, const std::function<bool()>& cancelled, const std::function<void(size_t seen)>& progress = {});
// "ps3" or "psvita" for one of Sony's update files (its first bytes and size); empty: something else.
std::string firmwareSystem(const std::filesystem::path& file);

// Copies the files under the names emulators know into `library` (<base>/bios) and into each folder of `places` for its
// systems (empty: every one). A file that is already there stays. Returns how many of the player's files are now in place.
struct Place { std::filesystem::path folder; std::vector<std::string> systems; };
size_t collect(const std::vector<Owned>& files, const std::filesystem::path& library, const std::vector<Place>& places);

Index loadIndex(const std::filesystem::path& cache_file);
bool saveIndex(const std::filesystem::path& cache_file, const Index& index);

// Scans `roots` (max 32 MiB/file, max depth 3), reusing MD5s from `previous` when size+mtime match.
Index scan(const std::vector<std::filesystem::path>& roots, const Index& previous);

// Evaluates BIOS readiness for an emulation platform folder ("psx", "ps2", "dreamcast", ...).
SystemStatus checkSystem(std::string_view system_folder, const Index& index);

} // namespace emulation_bios
