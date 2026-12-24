#pragma once
// Launchme's own updates from its GitHub releases: the latest release's version, package and
// SHA-256, the package unpacked next to the running launcher and swapped in (the running EXE is
// renamed, never overwritten, so Windows lets it go on running), then the old files removed on the
// next start. No network or process here; src/app/updates.cpp drives it.
// macOS: a release with a Mac package (launchme-<version>-macos-arm64.zip) is announced and its page
// opened; the application is unsigned, so swapping it in place would only bring its quarantine back.
// Linux: the package is the AppImage itself (launchme-<version>-x86_64.AppImage, beside the Windows
// zip in the same release). Only a launcher running as an AppImage ($APPIMAGE) updates itself; `app`
// is then the AppImage's folder and the one staged file is named as the running AppImage, which is
// replaced atomically (rename(2) over it; the old copy kept as a hard link for rollback).
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updater {
inline constexpr wchar_t latest_url[] = L"https://api.github.com/repos/uxandai/launchme/releases/latest";
// The beta channel looks through the newest ones, pre-releases too: the first answer leaves them out.
inline constexpr wchar_t all_url[] = L"https://api.github.com/repos/uxandai/launchme/releases?per_page=20";
inline constexpr wchar_t releases_page[] = L"https://github.com/uxandai/launchme/releases";
// Downloads only from the repository's releases and GitHub's asset storage it redirects to.
bool allowedDownload(std::wstring_view url);

struct Release {
    std::wstring version;     // "0.1.8", a pre-release "1.3.0-beta" or "1.3.0-beta.2" (the tag without its "v").
    bool beta = false;        // A pre-release.
    std::wstring page;        // The release's page on GitHub.
    std::wstring package_url; // launchme-<version>-win64.zip (Linux: launchme-<version>-x86_64.AppImage)
    uint64_t package_size = 0;
    std::string sha256;       // Lower-case hex; from the asset's digest, else the notes' "SHA-256:" line.
    std::wstring notes;       // The changelog as written (Markdown): model/release_notes.hpp.
    // launchme-<version>-win64-setup.exe (installer/launchme.iss) and its asset digest, for a
    // system-wide install, which cannot swap its own files; empty when the release has none.
    std::wstring installer_url;
    uint64_t installer_size = 0;
    std::string installer_sha256;
};
// GitHub's releases/latest answer. nullopt: not a release with the Windows package and its hash
// (Linux: the AppImage and its hash, or this launcher is not running as an AppImage).
std::optional<Release> parseRelease(std::string_view json); // The stable channel: a pre-release is none.
std::optional<Release> parseReleases(std::string_view json); // The beta channel: the newest of all_url's list, stable or not.
#ifndef _WIN32
// The running AppImage ($APPIMAGE, an absolute path to a file); nullopt: not run as one, no self-update.
std::optional<std::filesystem::path> appImage();
#endif
// "0.1.10" > "0.1.9", "1.3.1" > "1.3.0-beta.2" > "1.3.0-beta"; anything else than x.y.z[-beta[.n]] is never newer.
bool isBeta(std::wstring_view version);
bool newer(std::wstring_view candidate, std::wstring_view current);

// SHA-256 of a file in lower-case hex; empty when it cannot be read.
std::string sha256File(const std::filesystem::path& file);

// The package unpacked into `staging` (a new folder): its "launchme/" prefix stripped, paths checked
// (no absolute, drive or ".." parts), at most 2000 files and 1 GiB. Returns the relative paths of
// the files, or nullopt with `error`. Linux: the package must be an x86-64 ELF executable with the
// AppImage type 2 mark ("AI\x02"); it is staged as the running AppImage's file name.
std::optional<std::vector<std::filesystem::path>> unpack(const std::filesystem::path& zip, const std::filesystem::path& staging, std::wstring& error);

// Swaps the staged files into `app`: each existing file becomes "<name>.update-old" first (the
// running EXE too), then the new one moves in. Any failure puts every file back. Files the package
// does not have (private plugins, settings) stay as they are.
bool apply(const std::filesystem::path& staging, const std::vector<std::filesystem::path>& files, const std::filesystem::path& app, std::wstring& error);
// The swapped-in files back out (the new EXE did not start): the .update-old ones return.
void rollback(const std::filesystem::path& app, const std::vector<std::filesystem::path>& files);
// After the restart: every "*.update-old" under `app` and the staging folder removed (best effort).
void cleanup(const std::filesystem::path& app);
#ifdef _WIN32
// installer/launchme.iss's per-user uninstall entry (its AppId). When `app` is the folder it
// installed to, its DisplayVersion follows a self-update, so Settings → Apps and winget see it.
inline constexpr wchar_t uninstall_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{97E152F6-543A-4A06-B825-E709B1738F2A}_is1";
void recordInstalledVersion(const std::filesystem::path& app, std::wstring_view version);
// `app` is the installer's system-wide copy (its entry under HKLM, Program Files): it updates by
// running the new Setup elevated.
bool systemInstall(const std::filesystem::path& app);
#endif
inline constexpr wchar_t old_suffix[] = L".update-old";
inline constexpr wchar_t work_folder[] = L".update"; // <app>\.update: the package and its staging.
}
