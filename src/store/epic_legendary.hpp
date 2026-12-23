#pragma once
#include <algorithm>
#include "epic_account.hpp"
#include "../net/json.hpp"

#include <map>

namespace epic {
std::wstring quoteArgument(std::wstring_view);
std::optional<unsigned> downloadPercent(std::string_view line); // Hundredths of an actual reported percent.
// What the helper's lines say of a download, in bytes: "Download size: 1.00 MiB", "Downloaded: 0.50 MiB". Until the
// size is known, and with a helper that prints none, the percent alone (hundredths of 10000).
class DownloadLines {
public:
    // True when the line changed done or total.
    bool feed(std::string_view line);
    uint64_t done() const { return total_ ? std::min(done_, total_) : percent_; }
    uint64_t total() const { return total_ ? total_ : percent_ ? 10000 : 0; }
private:
    uint64_t done_ = 0, total_ = 0;
    unsigned percent_ = 0;
};
std::optional<GameAction> launchAction(const json::Value&, const std::filesystem::path& install);
std::vector<Game> installedGames(const std::filesystem::path& root);
// Those of them that are builds for `system`, app → installed version (installed.json): Aktualizuj when Epic's differs.
std::map<std::string, std::string> installedVersions(const std::filesystem::path& root, GameSystem system = GameSystem::windows);
// "Odinstaluj" for a game Launchme installed through Legendary (the Epic launcher does not know
// it): Legendary deletes it, then Launchme's installation marker goes. Worker only.
bool uninstallManaged(const std::filesystem::path& root, const Game& game, const Cancel& cancel);
// Fetches a pinned, SHA-256-verified helper. Does not log in or run a game.
std::filesystem::path prepareLegendary(const std::filesystem::path& root, const Cancel&);
struct ProcessResult { bool ok = false; std::string output; };
struct LegendaryOperations {
    std::function<std::filesystem::path(const std::filesystem::path&, const Cancel&)> prepare;
    std::function<ProcessResult(const std::filesystem::path&, const std::filesystem::path&, const std::vector<std::wstring>&,
        const Cancel&, const std::function<void(std::string_view)>&)> invoke;
    std::function<std::string(const std::wstring& url)> fetch; // A public list; empty: not there.
};
bool uninstallManaged(const std::filesystem::path& root, const Game& game, const Cancel& cancel, const LegendaryOperations& operations);
std::unique_ptr<Runner> makeRunner(const std::filesystem::path&, LegendaryOperations);
}
