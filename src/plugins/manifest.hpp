#pragma once
#include "json.hpp"
#include "../model/game.hpp"
#include <optional>

namespace plugins {
// Packages carry one native library for one system; others are refused when installed.
#ifdef _WIN32
inline constexpr std::string_view host_architecture = "windows-x64", library_extension = ".dll";
#elif defined(__APPLE__) && defined(__aarch64__)
inline constexpr std::string_view host_architecture = "macos-arm64", library_extension = ".so";
#elif defined(__APPLE__)
inline constexpr std::string_view host_architecture = "macos-x64", library_extension = ".so";
#elif defined(__aarch64__)
inline constexpr std::string_view host_architecture = "linux-arm64", library_extension = ".so";
#else
inline constexpr std::string_view host_architecture = "linux-x64", library_extension = ".so";
#endif
inline constexpr int host_sdk = 6; // What this Launchme gives plugins (docs/plugins/API.md).
struct Text {
    std::wstring pl, en;
    std::wstring localized() const { return i18n::english() ? en : pl; }
};
struct Setting {
    std::string id, type;
    Text title;
    json::Value initial;
    std::vector<std::pair<std::string, Text>> choices;
    bool accepts(const json::Value& value) const;
};
struct Contribution {
    std::string id, command, source, kind; // kind: menu, context, widget, catalog, details, library, downloads, achievements, launch, page, badges, game_companion
    std::string platform; // context, details: only this system's games ("Switch"; Game::platform).
    Text title, text;
    bool active_game = false; // Widget requests/activation get the current running game.
    std::string glyph; // Optional native quick-bar symbol: store (default), server-download.
};
struct Manifest {
    std::string id, version, entry;
    Text name, description;
    std::vector<Setting> settings;
    std::vector<Contribution> contributions;
    std::vector<std::string> tags;
    int sdk = 1; // docs/plugins/API.md, "SDK 2".
    std::vector<std::string> network; // Sites Launchme may fetch from for it (host_requests.hpp).
    bool game_files = false; // Told an emulated Switch game's title ID and its own mods there (game_mods.hpp).
    bool host_translate = false; // SDK 6: may ask host to translate via saved DeepL key without seeing the secret.
    bool library = false; // Public game identity/title snapshots in command/widget requests.
    std::string icon; // Optional package-local PNG, rendered as a circle.
    std::string thumbnail; // Optional package-local PNG or JPEG, 16:9: its tile in the shop.
    std::wstring icon_text; // Optional 1-3 character monogram / image fallback.
};
bool identifier(std::string_view value);
bool packagePath(std::string_view value);
Manifest parseManifest(std::string_view bytes); // throws descriptive std::runtime_error
bool matches(const Contribution& item, const Game& game);
std::string gameJson(const Game& game, int sdk = 1); // From SDK 4 with lastPlayed.
std::string achievementGameJson(const Game& game); // gameJson plus sourceId, platform, rom, installDirectory, executable.
struct CatalogResult { std::vector<Game> games; std::wstring error; };
CatalogResult parseCatalog(const json::Value& value, const std::string& owner);
std::optional<std::vector<uint32_t>> parseLibrarySupplement(const json::Value& value);
}
