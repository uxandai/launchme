#pragma once
// Emulation BIOS verifier: builds an incremental MD5 index of the user's BIOS folder(s) cached
// by (path, size, mtime) so unchanged files are never re-hashed, and reports per-system BIOS
// readiness before launching emulated games. Never downloads BIOS files.
#include <cstdint>
#include <filesystem>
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

Index loadIndex(const std::filesystem::path& cache_file);
bool saveIndex(const std::filesystem::path& cache_file, const Index& index);

// Scans `roots` (max 32 MiB/file, max depth 3), reusing MD5s from `previous` when size+mtime match.
Index scan(const std::vector<std::filesystem::path>& roots, const Index& previous);

// Evaluates BIOS readiness for an emulation platform folder ("psx", "ps2", "dreamcast", ...).
SystemStatus checkSystem(std::string_view system_folder, const Index& index);

} // namespace emulation_bios
