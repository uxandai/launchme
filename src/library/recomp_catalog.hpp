#pragma once
// Recompy: the catalogue of PC ports made by recompiling console games. The data is RecompLauncher's
// (https://recomplauncher.com, by Ripalda / elripalda), fetched as one JSON file, kept in
// <config>/recomps/catalog.json and asked for again only every few hours; the last good copy serves
// offline. Parsing, choosing a build and filtering are pure.
#include "../model/game_system.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace recomp {
inline constexpr const wchar_t* catalog_url = L"https://recomplauncher.com/pc-catalog.json";
inline constexpr const wchar_t* catalog_page = L"https://recomplauncher.com";
inline constexpr const wchar_t* catalog_project = L"https://github.com/elripalda/RecompLauncher";
inline constexpr const wchar_t* catalog_author = L"Ripalda (elripalda)";
inline constexpr size_t max_catalog = 48 * 1024 * 1024;
inline constexpr int64_t refresh_seconds = 6 * 3600;      // The store page's own refresh.
inline constexpr int64_t manual_refresh_seconds = 5 * 60; // F5 within this time shows the copy at hand.

// A second list, for the ports the catalogue does not have: names and project pages only, nothing to install from.
// Data: recompiled-games-list by wangxiaoxiang5599, CC BY 4.0.
inline constexpr const wchar_t* list_url = L"https://raw.githubusercontent.com/wangxiaoxiang5599/recompiled-games-list/main/data/recompiled-games.json";
inline constexpr const wchar_t* list_page = L"https://github.com/wangxiaoxiang5599/recompiled-games-list";

using System = GameSystem;
constexpr System hostSystem() { return hostGameSystem(); }

// A release's file for one system.
struct Build {
    std::string file;    // Exact asset name; empty: only `pattern` is known (looked up in the release).
    std::string pattern; // "Dusklight-*-windows-*.zip".
    std::string sha256;  // Lowercase; empty when the catalogue has none.
    std::string scan;    // "green", "yellow", "red", "pending" or empty.
    std::string tag;
    std::wstring url;    // Its direct address, for a project that does not release on GitHub or GitLab (emulator_install.cpp).
    std::string manifest; // recomplauncher.json of this very release, as JSON; empty: none.
    bool easy = false;    // The manifest asks for the player's files or prepares the game itself.
    bool present() const { return !file.empty() || !pattern.empty(); }
};

struct App {
    std::string id;
    std::wstring name;   // The project: "Unleashed Recompiled".
    std::wstring game;   // The game it runs: "Sonic Unleashed".
    std::wstring author;
    std::string origin;  // "x360", "n64"…
    std::string title_id, achievements_folder; // Xbox 360 title ID (8 hex) and where ReXGlue writes unlocks.
    std::string repo, host; // "owner/name"; host empty: GitHub.
    std::string version, size;
    std::string updated, added; // ISO dates (…T…), comparable as text.
    std::wstring description, needs, note, license;
    std::vector<std::wstring> steps; // What the player does by hand after unpacking.
    std::string genre;
    std::wstring summary, developer, publisher, genres;
    std::string released; // The original game's date.
    int rating = 0;
    uint64_t downloads = 0, stars = 0;
    std::string cover, hero, logo, icon;
    std::string group; // The same game's other ports share it.
    int order = 1 << 20;
    Build windows, gnu, mac;
    std::string engine;  // "nxnative": built on this Mac from the player's copy (nxnative.hpp); empty: a release of its own.
    std::vector<std::pair<std::wstring, std::wstring>> issues; // Its open problems: title, page.
    bool soon = false, ai = false, handheld = false;
    std::vector<System> listed; // From the second list: the systems it runs on; the files are on its project's page.
    std::string stage;          // Of those: "Working", "Beta" or "Early".
    std::wstring search; // Folded names, for typing.

    const Build& build(System system) const { return system == System::windows ? windows : system == System::mac ? mac : gnu; }
    std::wstring title() const { return game.empty() ? name : game; }
};

struct Catalog {
    std::vector<App> apps;
    std::string updated;
    std::vector<std::pair<std::string, std::wstring>> origins; // In the catalogue's order.
    std::unordered_map<std::string, std::string> picks;        // Group → the port shown first.
    std::unordered_map<std::string, std::wstring> titles;      // Group → the game's name.
    std::vector<std::string> featured;
    std::unordered_map<std::string, size_t> index;             // Id → apps.
    const App* find(const std::string& id) const;
    std::wstring originName(const std::string& id) const;
};

std::optional<Catalog> parseCatalog(std::string_view bytes);
std::optional<Catalog> parseList(std::string_view bytes); // The second list.
void merge(Catalog& into, Catalog more);                  // Only projects `into` does not have; a known game's port joins its others.

// The build an app offers this machine: its own system's, else on Linux and macOS the Windows one (Proton/Wine).
std::optional<System> systemFor(const App& app, System host);
bool listedFor(const App& app, System host); // Only its project's page, for this machine.
bool blocked(const Build& build); // The scan found it harmful: never installed.
// GitHub's or GitLab's address of a release file; empty for a repository or name that cannot be one.
std::wstring downloadUrl(const App& app, const Build& build, const std::string& file);
std::wstring projectUrl(const App& app);
bool validId(std::string_view id);
bool matches(std::string_view pattern, std::string_view name); // '*' only, ASCII case ignored.
// "28 MB", "1.4 GB" → bytes; 0 when unreadable.
uint64_t sizeBytes(std::string_view text);

enum class Sort { popular, added, updated, stars, name };
struct Filter {
    std::string origin, genre;
    Sort sort = Sort::popular;
    bool easy = false, installed = false, no_ai = false, native = false; // native: made for this very system.
    std::wstring query;
    int active() const { return (origin.empty() ? 0 : 1) + (genre.empty() ? 0 : 1) + (easy ? 1 : 0) + (installed ? 1 : 0) + (no_ai ? 1 : 0) + (native ? 1 : 0); }
};
// One game: the port shown first and every other one (`versions` holds `app` too, best first).
struct Entry { size_t app = 0; std::vector<size_t> versions; };
std::vector<Entry> select(const Catalog& catalog, const Filter& filter, System host, const std::set<std::string>& installed);
std::vector<size_t> versionsOf(const Catalog& catalog, const App& app, System host);

struct Loaded { std::optional<Catalog> catalog; bool fetched = false, failed = false; int64_t age = 0; };
// Worker. `download` writes the catalogue to a file (empty: the network).
using Download = std::function<bool(const std::wstring& url, const std::filesystem::path& file)>;
struct Source { // Where a catalogue comes from; `name`: its files in `folder`.
    std::wstring url = catalog_url, name = L"catalog";
    std::optional<Catalog> (*parse)(std::string_view bytes) = parseCatalog;
};
Loaded loadCatalog(const std::filesystem::path& folder, int64_t now, int64_t max_age, const Download& download = {}, const Source& source = {});
}
