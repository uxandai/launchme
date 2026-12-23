#pragma once
// Helpers shared by the Zapisy files (save_backups.cpp, save_center.cpp, save_center_rows.cpp).
#include "../model/counts.hpp"
#include "../i18n/size_text.hpp"
#include "../model/game.hpp"
#include "../library/emulators.hpp"
#include "../library/save_snapshots.hpp"
#include "../platform/unix_time.hpp"
#include "../platform/user_config.hpp"
#include "../i18n/i18n.hpp"

#include <algorithm>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <string>
#include <string_view>

namespace save_center {
// Launchme's own backups: <data>\save-backups\games\<key> and …\emulators\<id>.
inline std::filesystem::path root() { return userConfigDirectory() / L"save-backups"; }
inline std::filesystem::path gamesRoot() { return root() / L"games"; }
inline std::filesystem::path emulatorsRoot() { return root() / L"emulators"; }
// Ludusavi's copy made before a restore (its own --path, outside Ludusavi's backups and their limit).
inline std::filesystem::path ludusaviUndoRoot() { return root() / L"ludusavi-before-restore"; }
// gameSaves' backup to restore meaning that copy (no copy made before it: it would replace what it restores).
inline constexpr std::wstring_view undo_backup = L"\x1F" L"before-restore";

// A game an emulator runs (a ROM, not "Pokazuj jako" over a PC game): Ludusavi's data set (PCGamingWiki)
// knows PC games only, and by the ROM's title it would find, and back up, the PC release's saves instead;
// Launchme copies the emulator's save files of it itself.
inline bool emulatorGame(const Game& game) { return game.kind == GameKind::nonsteam && !game.platform.empty() && game.platform != L"PC" && !game.rom.empty(); }


// An emulator as the player knows it: a profile set up by hand ("Switch 2") by its program, "Lichii".
inline std::wstring emulatorName(std::wstring_view id, const std::filesystem::path& program) {
    const auto* info = emulators::find(id);
    if (info && !info->manual_only) return std::wstring(info->name);
    auto name = program.stem().wstring();
    if (!name.empty()) { name.front() = static_cast<wchar_t>(std::towupper(name.front())); return name; }
    return info ? std::wstring(info->name) : std::wstring(id);
}

// "Dziś, 14:32", "Wczoraj, 09:05", "18.12.2026, 14:32"; empty for 0.
inline std::wstring whenLabel(uint64_t seconds) {
    if (!seconds) return {};
    const auto local = [](uint64_t at) {
        const auto value = static_cast<std::time_t>(at);
        std::tm result{};
#ifdef _WIN32
        localtime_s(&result, &value);
#else
        localtime_r(&value, &result);
#endif
        return result;
    };
    const auto when = local(seconds), now = local(unix_time::now());
    wchar_t time[16]{};
    std::wcsftime(time, 16, L"%H:%M", &when);
    auto midnight = [](std::tm day) { day.tm_hour = day.tm_min = day.tm_sec = 0; day.tm_isdst = -1; return std::mktime(&day); };
    const auto days = static_cast<long long>(std::difftime(midnight(now), midnight(when)) / 86400.0 + 0.5);
    if (days == 0) return std::wstring(tr(L"Dziś")) + L", " + time;
    if (days == 1) return std::wstring(tr(L"Wczoraj")) + L", " + time;
    wchar_t date[32]{};
    std::wcsftime(date, 32, L"%d.%m.%Y", &when);
    return std::wstring(date) + L", " + time;
}

inline std::wstring filesLabel(uint32_t files, uint64_t bytes) {
    return counts::files(files) + L" · " + size_text::of(bytes);
}

// How many backups each game keeps: AppSettings::save_backup_keep (1, 3, 5 or 10).
inline int keepCount(const AppSettings& settings) { return std::clamp(settings.save_backup_keep, 1, 10); }
inline constexpr int limit_choices[] = {0, 1, 5, 10, 25, 50, 100}; // GB; 0: no limit.
inline uint64_t limitBytes(const AppSettings& settings) { return static_cast<uint64_t>(std::max(settings.save_backup_limit_gb, 0)) << 30; }
// Launchme's backups past the limit go, oldest first (each one's newest stays); the backups removed.
inline uint32_t applyLimit(uint64_t limit) {
    return limit ? save_snapshots::limit({gamesRoot(), emulatorsRoot()}, limit).removed : 0;
}
// Ludusavi's title of a game (empty: none): the player's own game of that name in its settings, else its data
// set's by the ID, else by the title. And a game's own folders put into (empty: taken out of) those settings.
// Both run Ludusavi: worker threads only (save_folders.cpp).
std::wstring findTitle(const std::filesystem::path& program, const ludusavi::Query& query);
bool writeCustomGame(const std::filesystem::path& program, const std::wstring& title, const std::vector<std::filesystem::path>& folders);
} // namespace save_center
