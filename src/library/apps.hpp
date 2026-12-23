#pragma once
// Aplikacje: programs that are no games but stand in the library beside them (GameSource::app, key "app:<id>"):
// the ones found on this computer (the store clients of launchers.hpp, Discord, Spotify, Stremio, VLC...) and those
// the player adds from disk. The choice is one JSON file in the configuration folder,
// {"version":1,"shown":{"<id>":true},"added":[{"id","name","path","arguments"}]}. Off until the player switches the
// source on; they open like any program, without play time, achievements or a place among the recent games.
#include "../model/game.hpp"
#include "../store/launchers.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace apps {
// A well-known app: where each system keeps it. The store clients are launchers::catalog()'s.
struct Known {
    std::string_view id;
    std::wstring_view name;
    bool offered = true;                          // Shown as soon as it is found; the others wait in the settings.
    std::array<std::wstring_view, 2> windows{};   // %NAME% expanded.
    std::wstring_view windows_arguments{};
    std::array<std::wstring_view, 2> mac{};       // Bundles in the application folders.
    std::array<std::string_view, 2> flatpak{};
    std::array<std::wstring_view, 2> commands{};  // Linux, on PATH.
};
std::span<const Known> catalog();

// A program of this computer the library can show.
struct Found {
    std::string id;
    std::wstring name;
    std::filesystem::path program;
    std::wstring arguments;
    bool offered = true;
    bool operator==(const Found&) const = default;
};
// Every known app on this computer, the store clients first (emulators have their own place).
std::vector<Found> detect(const launchers::Probe& probe);

inline constexpr size_t max_added = 200;
struct Added {
    std::string id; // 16 hex digits.
    std::wstring name;
    std::filesystem::path path;
    std::wstring arguments;
    bool operator==(const Added&) const = default;
};
struct Choice {
    std::map<std::string, bool, std::less<>> shown; // The player's own answers; the rest follow Found::offered.
    std::vector<Added> added;
    bool readable = true; // False: not this format; a copy is kept before the file is written again.
};
bool shown(const Choice& choice, const Found& app);
bool valid(const Added& app);
Choice parse(std::string_view bytes);
std::string format(const Choice& choice);
Choice load(const std::filesystem::path& file);
bool save(const Choice& choice, const std::filesystem::path& file);

// The name of a program the player picked: "vlc.exe" is VLC, "Notion.app" Notion.
std::wstring nameOf(const std::filesystem::path& program);
Game makeGame(const Found& app);
Game makeGame(const Added& app, bool installed);
} // namespace apps
