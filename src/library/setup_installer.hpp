#pragma once
// Windows setup installer detection (.exe Inno Setup / NSIS, .msi), command line construction
// (native Windows or inside a Linux Wine/Proton prefix), and before/after executable snapshot
// diffing & ranking so standalone repacks/installers auto-detect the installed game binary.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace setup_installer {

enum class Kind { none, inno, nsis, msi, generic_exe };

struct Candidate {
    std::filesystem::path executable;
    std::wstring relative_label;
    std::wstring inferred_title;
    uint64_t bytes = 0;
    int score = 0;
};

struct SnapshotEntry {
    uint64_t bytes = 0;
    uint64_t mtime = 0;
};
using Snapshot = std::unordered_map<std::string, SnapshotEntry>;

// Returns true for bundled uninstallers, crash handlers, and runtime redistributables that must
// never be mistaken for either a game installer or an installed game binary.
bool isIgnoredHelperName(std::wstring_view filename);

// Sniffs the first 8 MiB of `file` to classify Inno Setup, NSIS, MSI, or generic Windows .exe.
Kind detect(const std::filesystem::path& file);
Kind classifyBytes(std::wstring_view filename, const uint8_t* data, size_t size);

// Converts a host path into a Windows path (Z:\... when running inside Wine/Proton on Linux).
std::wstring windowsPath(const std::filesystem::path& path, bool wine_mode);

struct Command {
    std::wstring program;
    std::wstring arguments;
};

// Builds the interactive (or silent) installer launch command, pre-filling target_dir when supported.
Command buildCommand(Kind kind, const std::filesystem::path& installer_file,
                     const std::filesystem::path& target_dir, bool silent, bool wine_mode);

// Captures all .exe files under `roots` (max depth 6) so post-install diff finds only new binaries.
Snapshot captureSnapshot(const std::vector<std::filesystem::path>& roots);

// Compares pre- and post-install snapshots, filters out helpers/uninstallers/crash handlers, and
// returns plausible game executables sorted best-first.
std::vector<Candidate> rankNewExecutables(const Snapshot& before,
                                          const std::vector<std::filesystem::path>& roots,
                                          const std::filesystem::path& installer_file = {});

// Infers a clean game title from an installer path (e.g., "setup.exe" inside "Hades II FitGirl" -> "Hades II").
std::wstring inferTitleFromInstaller(const std::filesystem::path& installer_file);

} // namespace setup_installer
