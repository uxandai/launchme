#pragma once
// macOS: the ways to play a Windows game bought on Steam, and the community patches of the Mac Steam
// client among them (Ustawienia → Aurelia → Gry Windows ze Steam; src/app/steam_patch.cpp).
//   wine        the default: a separate Windows Steam client in Wine, through Aurelia. The Mac's own
//               Steam is not touched.
//   <project>   a third-party project that switches Steam Play on inside the Mac client. It loads its own
//               library into Steam.app (Info.plist's LSEnvironment) and replaces Valve's signature, so a
//               Steam update can undo it. Launchme never changes Steam.app itself: it downloads the
//               project's own release (pinned, SHA-256) and opens it; the same package undoes it.
// Portable, so the reading of Steam.app is tested everywhere; only the macOS build offers any of this.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace steam_patch {
inline constexpr std::string_view wine_mode = "wine";

// What a way is, who it is for, what it gives and what it costs: the card it is chosen by. All trKey.
struct Way {
    const wchar_t* what;
    const wchar_t* audience;
    const wchar_t* gains[2];
    const wchar_t* costs[2];
};
const Way& wineWay();

struct Project {
    std::string_view id;      // The settings value ("steamplay-mac").
    const wchar_t* name;
    const wchar_t* version;
    Way way;
    const wchar_t* install_hint; // trKey: what to press in the package that opened.
    const wchar_t* undo_hint;    // trKey
    const wchar_t* url;
    const wchar_t* file;      // The package's name in <config>/steam-patch.
    std::string_view sha256;  // Lower-case hex.
    uint64_t size;
    int needs_macos;          // The first major version it runs on.
    const wchar_t* page;
};
std::span<const Project> projects();
const Project* project(std::string_view id);
// The setting's value: a known project's id, else "wine".
std::string_view mode(std::string_view saved);

struct Status {
    bool steam = false;    // Steam.app is there.
    bool patched = false;  // It loads a project's library.
    bool leftovers = false; // The project's files are there although Steam is not patched (a Steam update).
};
// `application`: Steam.app; `support`: ~/Library/Application Support.
Status inspect(const std::filesystem::path& application, const std::filesystem::path& support);
Status inspect(); // This Mac's.
int macosVersion(); // The major version; 0 elsewhere.

enum class Result { opened, cancelled, network, checksum, failed };
// The package, downloaded unless a verified copy is there, then opened in Finder. macOS checks it as it
// checks any download (the quarantine mark is set as a browser sets it). Blocking.
Result open(const Project& project, const std::filesystem::path& config, const std::function<bool()>& cancel);
}
