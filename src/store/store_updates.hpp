#pragma once
// Game updates of the stores whose games Launchme installs itself: Epic (Legendary), GOG (offline
// installers) and Amazon (Nile). Xbox has its own (xbox_account: `updates`), Steam and Aurelia theirs.
// Pure answers to compare: what the store offers now against what is installed; the questions
// themselves go through the account workers (src/app/store_updates.cpp), the token never here.
#include "gog_install.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace store_updates {
// Epic's current Windows builds (label Live), as Legendary asks for them (`get_game_assets`).
inline constexpr wchar_t epic_assets_url[] = L"https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/public/assets/Windows?label=Live";
// The same for the macOS builds, whose versions differ.
inline constexpr wchar_t epic_mac_assets_url[] = L"https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/public/assets/Mac?label=Live";
// appName → buildVersion from that answer (a JSON array); empty when it cannot be read.
std::map<std::string, std::string> epicBuilds(std::string_view json);
// The installed apps (app → installed version) whose current build differs; an unknown side is no update.
std::set<std::string> epicUpdates(const std::map<std::string, std::string>& installed, const std::map<std::string, std::string>& builds);

// GOG: the offline installer a game was installed with, kept next to its installation marker
// (<config>/installed/gog/<product>.version: the variant's id, then its version).
struct GogInstalled {
    std::string variant;
    std::string version;
};
std::wstring gogProductsUrl(std::string_view product); // api.gog.com/products/<id>?expand=downloads
std::filesystem::path gogVersionFile(const std::filesystem::path& config, std::string_view product);
std::optional<GogInstalled> readGogInstalled(const std::filesystem::path& config, std::string_view product);
bool writeGogInstalled(const std::filesystem::path& config, std::string_view product, const GogInstalled&);
// The same installer (its id) has another version now. Without a version on either side: no update.
bool gogUpdate(const GogInstalled&, const std::vector<gog::InstallerVariant>&);

// Amazon: `nile list-updates --json` prints the product ids with an update as one JSON array.
std::set<std::string> amazonUpdates(std::string_view output);

// The key of a game's update in Launcher's list: "<store>:<id>".
std::string key(std::string_view store, std::string_view id);
}
