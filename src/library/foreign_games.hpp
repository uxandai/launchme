#pragma once
// Games added by hand to another launcher, which no store lists: Heroic's sideloaded ones (every system),
// Lutris' without a store and Bottles' library (Linux). Store games of those launchers are in the library
// already (heroic.hpp, lutris.hpp). On a Mac also the applications CrossOver makes for the programs in its bottles. Kopia i przenoszenie adds them as "Gry dodane ręcznie": a native
// program starts on its own, one in a prefix through the launcher that keeps the prefix.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace foreign_games {
struct Found {
    std::string launcher; // "Heroic", "Lutris", "Bottles", "CrossOver".
    std::wstring name;
    std::filesystem::path program;
    std::wstring arguments;
    std::filesystem::path directory; // Empty: the program's folder.
    bool operator==(const Found&) const = default;
};

// <heroic>/sideload_apps/library.json: {"games":[{app_name, title, is_installed, browserUrl, install:{executable, platform}}]}.
// `host`: "windows", "linux" or "mac", whose programs start directly; `heroic`: its program for the others (empty: left out).
std::vector<Found> parseHeroic(std::string_view json, std::string_view host, const std::filesystem::path& heroic);
// Bottles' library.yml: {<uuid>: {bottle: {name, path}, id, name}}. `runner`: bottles-cli, or flatpak with `before`.
std::vector<Found> parseBottles(std::string_view yaml, const std::filesystem::path& runner, const std::wstring& before);

// The applications in `folder` (~/Applications/CrossOver) and its folders; each opens its Windows program.
std::vector<Found> crossover(const std::filesystem::path& folder);

// Everything on this computer, by launcher and name. Reads files only; runs nothing. For a worker.
std::vector<Found> scan();
}
