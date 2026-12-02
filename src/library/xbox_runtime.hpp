#pragma once
// Optional Xbox / GDK Nexus Runtime support for Linux Proton builds:
// Detects Proton builds shipping `files/lib/wine/x86_64-windows/xgameruntime.dll` and optional
// `XODUS_NEXUS_PATCH.json` (feature flags + SHA-256 checksums for components like `libnghttp2.dll`),
// provisions `system32` safely (SHA-256 verified, symlink-safe, `.launchme-backup` for existing DLLs),
// and produces the direct Proton launch environment (`UMU_ID=launchme-xbox`, `UMU_USE_STEAM=0`,
// `WINEDLLOVERRIDES=libnghttp2=n`). Portable & unit-tested on both Windows and Linux.
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xbox_runtime {

inline constexpr const char* xgameruntime_rel = "files/lib/wine/x86_64-windows/xgameruntime.dll";
inline constexpr const char* patch_file_name = "XODUS_NEXUS_PATCH.json";
inline constexpr const char* backup_suffix = ".launchme-backup";

struct Info {
    std::filesystem::path root;            // Proton build root (holds `proton` and `files/`).
    std::string pe_arch = "x86_64-windows";
    std::vector<std::string> features;     // e.g. "xodus-tcp-bridge-v1", "xuser-offline-identity-v2", "cloud-saves-pr28"
    std::map<std::string, std::string> component_sha256; // filename -> expected lowercase SHA-256

    bool hasFeature(std::string_view f) const;
    bool hasServiceBridge() const { return hasFeature("xodus-tcp-bridge-v1"); }
    bool supportsOffline() const { return hasFeature("xuser-offline-identity-v2"); }
};

struct ProvisionResult {
    bool ok = false;
    std::vector<std::string> dll_overrides; // e.g. "libnghttp2=n"
    std::string error;
};

// Inspects a Proton build folder; returns nullopt if it does not ship `xgameruntime.dll` + `proton`.
std::optional<Info> inspect(const std::filesystem::path& proton_root);

// Parses `XODUS_NEXUS_PATCH.json` into `Info::features` and `Info::component_sha256`.
bool parsePatchJson(std::string_view json_text, Info& out);

// Copies required system32 components (currently `libnghttp2.dll`) into `<prefix>/pfx/drive_c/windows/system32`
// (or `<prefix>/drive_c/windows/system32`), verifying SHA-256 when listed in `XODUS_NEXUS_PATCH.json`,
// never writing through symlinks, and backing up any replaced file with `.launchme-backup`.
ProvisionResult provisionPrefix(const Info& runtime, const std::filesystem::path& prefix);

// Environment variables that select the plain Proton route without starting steam.exe under umu.
std::map<std::string, std::string> launchEnv(const ProvisionResult& provision);

} // namespace xbox_runtime
