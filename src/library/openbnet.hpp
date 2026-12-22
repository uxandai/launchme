#pragma once
#include "store_adapter.hpp"

namespace openbnet {
inline constexpr wchar_t repository[] = L"https://github.com/GloriousEggroll/openbnet";
struct Locations {
    std::filesystem::path program, settings, games;
    bool native_windows = false;
};
Locations locations(const std::filesystem::path& games = {});
void addAccountVariants(std::vector<Game>& games, const std::string& account);
std::string product(const Game& game);
// Display only. The helper resolves its launch command from the product configuration.
std::filesystem::path installedProgram(const Game& game);
// Some products start a switcher which selects a versioned game executable.
std::wstring_view runtimeForSwitcher(const std::filesystem::path& program);
std::filesystem::path savedFolder(const std::filesystem::path& records, const std::string& code);
bool remember(const std::filesystem::path& records, const std::string& code, const std::filesystem::path& folder);
bool ready(const std::filesystem::path& folder, const std::string& code);
// macOS: the game's Windows program is the target, which the launcher's Wine runs, and the helper wraps that command.
GameAction play(const std::filesystem::path& program, const std::filesystem::path& folder, const std::string& code);
// A missing helper leaves the existing store actions untouched.
void apply(StoreLibrary& library, const Locations& paths);
}
